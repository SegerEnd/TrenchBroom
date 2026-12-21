/*
 Copyright (C) 2026 Kristian Duske

 This file is part of TrenchBroom.

 TrenchBroom is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 TrenchBroom is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with TrenchBroom. If not, see <http://www.gnu.org/licenses/>.
 */

#include "fs/Reader.h"
#include "mdl/CatchConfig.h"
#include "mdl/LightmapPreview.h"

#include "kd/result.h"

#include "vm/approx.h"
#include "vm/vec.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{
namespace
{

using Bytes = std::vector<unsigned char>;

enum class BspVariant
{
  Quake,
  Bsp2,
  Bsp2Rmq,
  HalfLife,
  Ibsp,
  Qbism,
};

/** The formats of Quake and Half-Life name their materials in a lump of their own. */
bool isQuakeFamily(const BspVariant variant)
{
  return variant != BspVariant::Ibsp && variant != BspVariant::Qbism;
}

bool hasWideIndices(const BspVariant variant)
{
  return variant == BspVariant::Bsp2 || variant == BspVariant::Bsp2Rmq
         || variant == BspVariant::Qbism;
}

template <typename T>
void append(Bytes& bytes, const T value)
{
  auto buffer = std::array<unsigned char, sizeof(T)>{};
  std::memcpy(buffer.data(), &value, sizeof(T));
  bytes.insert(bytes.end(), buffer.begin(), buffer.end());
}

void appendName(Bytes& bytes, const std::string& name, const size_t size)
{
  for (size_t i = 0; i < size; ++i)
  {
    bytes.push_back(i < name.size() ? static_cast<unsigned char>(name[i]) : 0);
  }
}

void appendVec(Bytes& bytes, const vm::vec3f& value)
{
  append(bytes, value.x());
  append(bytes, value.y());
  append(bytes, value.z());
}

/** A minimal compiled map: one material and one quad per face, side by side. */
struct BspContents
{
  BspVariant variant = BspVariant::Qbism;
  std::string materialName = "test_material";
  vm::vec3f uAxis = {1.0f, 0.0f, 0.0f};
  vm::vec3f vAxis = {0.0f, -1.0f, 0.0f};
  int surfaceFlags = 0;
  std::array<unsigned char, 4> styles = {0, 255, 255, 255};
  int lightOffset = 0;
  size_t faceCount = 1;
  /** Set to give the last face to a brush entity with this classname. */
  std::string entityClassname;
  Bytes lighting;
  /** Set to add a BSPX DECOUPLED_LM lump for the faces. */
  std::optional<vm::vec<size_t, 2>> decoupledLightmapSize;
  /** Further BSPX lumps to write, by name. */
  std::vector<std::pair<std::string, Bytes>> bspxLumps;
};

Bytes buildBsp(const BspContents& contents)
{
  const auto wide = hasWideIndices(contents.variant);
  const auto quakeFamily = isQuakeFamily(contents.variant);

  auto planes = Bytes{};
  appendVec(planes, vm::vec3f{0, 0, 1});
  append(planes, 0.0f);       // distance
  append(planes, int32_t(2)); // type

  // one 64 by 64 quad per face, laid out along the y axis
  auto vertices = Bytes{};
  for (size_t i = 0; i < contents.faceCount; ++i)
  {
    const auto origin = vm::vec3f{0, float(i) * 128.0f, 0};
    for (const auto& vertex : {
           vm::vec3f{0, 0, 0},
           vm::vec3f{64, 0, 0},
           vm::vec3f{64, 64, 0},
           vm::vec3f{0, 64, 0},
         })
    {
      appendVec(vertices, origin + vertex);
    }
  }

  auto edges = Bytes{};
  for (size_t i = 0; i < contents.faceCount; ++i)
  {
    const auto firstVertex = uint32_t(i * 4);
    for (const auto [from, to] : {
           std::pair{0, 1},
           std::pair{1, 2},
           std::pair{2, 3},
           std::pair{3, 0},
         })
    {
      if (wide)
      {
        append(edges, firstVertex + uint32_t(from));
        append(edges, firstVertex + uint32_t(to));
      }
      else
      {
        append(edges, uint16_t(firstVertex + uint32_t(from)));
        append(edges, uint16_t(firstVertex + uint32_t(to)));
      }
    }
  }

  auto surfEdges = Bytes{};
  for (size_t i = 0; i < contents.faceCount * 4; ++i)
  {
    append(surfEdges, int32_t(i));
  }

  auto texInfo = Bytes{};
  appendVec(texInfo, contents.uAxis);
  append(texInfo, 0.0f); // u offset
  appendVec(texInfo, contents.vAxis);
  append(texInfo, 0.0f); // v offset
  if (quakeFamily)
  {
    append(texInfo, int32_t(0)); // miptex
    append(texInfo, int32_t(contents.surfaceFlags));
  }
  else
  {
    append(texInfo, int32_t(contents.surfaceFlags));
    append(texInfo, int32_t(0)); // value
    appendName(texInfo, contents.materialName, 32);
    append(texInfo, int32_t(-1)); // next texinfo
  }

  // the formats of Quake keep the names of their materials in a directory of their own
  auto materials = Bytes{};
  if (quakeFamily)
  {
    append(materials, int32_t(1)); // material count
    append(materials, int32_t(8)); // offset of the first material
    appendName(materials, contents.materialName, 16);
    append(materials, uint32_t(64)); // width
    append(materials, uint32_t(64)); // height
    for (size_t i = 0; i < 4; ++i)
    {
      append(materials, uint32_t(0)); // offset of the mip level
    }
  }

  auto faces = Bytes{};
  for (size_t i = 0; i < contents.faceCount; ++i)
  {
    if (wide)
    {
      append(faces, uint32_t(0));    // plane
      append(faces, int32_t(0));     // side
      append(faces, int32_t(i * 4)); // first surf edge
      append(faces, int32_t(4));     // surf edge count
      append(faces, int32_t(0));     // texinfo
    }
    else
    {
      append(faces, uint16_t(0));    // plane
      append(faces, int16_t(0));     // side
      append(faces, int32_t(i * 4)); // first surf edge
      append(faces, uint16_t(4));    // surf edge count
      append(faces, uint16_t(0));    // texinfo
    }
    for (const auto style : contents.styles)
    {
      append(faces, style);
    }
    append(faces, int32_t(contents.lightOffset));
  }

  // the world holds every face but the last one, which a brush entity holds when the map
  // has one
  auto entities = std::string{"{\n\"classname\" \"worldspawn\"\n}\n"};
  auto models = Bytes{};
  {
    const auto worldFaceCount =
      contents.entityClassname.empty() ? contents.faceCount : contents.faceCount - 1;

    const auto appendModel = [&](const size_t firstFace, const size_t faceCount) {
      for (size_t i = 0; i < 9; ++i)
      {
        append(models, 0.0f); // bounds and origin
      }
      for (size_t i = 0; i < (quakeFamily ? 5 : 1); ++i)
      {
        append(models, int32_t(0)); // head nodes and visible leaf count
      }
      append(models, int32_t(firstFace));
      append(models, int32_t(faceCount));
    };

    appendModel(0, worldFaceCount);
    if (!contents.entityClassname.empty())
    {
      appendModel(worldFaceCount, 1);
      entities += "{\n\"classname\" \"" + contents.entityClassname + "\"\n"
                  + "\"model\" \"*1\"\n}\n";
    }
  }

  auto bspxLumps = contents.bspxLumps;
  if (contents.decoupledLightmapSize)
  {
    auto decoupledLightmaps = Bytes{};
    for (size_t i = 0; i < contents.faceCount; ++i)
    {
      append(decoupledLightmaps, uint16_t(contents.decoupledLightmapSize->x()));
      append(decoupledLightmaps, uint16_t(contents.decoupledLightmapSize->y()));
      append(decoupledLightmaps, int32_t(contents.lightOffset));
      // project the quad onto the lightmap; the loader adds half a luxel to the offsets
      appendVec(decoupledLightmaps, vm::vec3f{1.0f / 32.0f, 0, 0});
      append(decoupledLightmaps, -0.5f);
      appendVec(decoupledLightmaps, vm::vec3f{0, 1.0f / 32.0f, 0});
      append(decoupledLightmaps, -0.5f - float(i) * 4.0f);
    }
    bspxLumps.emplace_back("DECOUPLED_LM", std::move(decoupledLightmaps));
  }

  const auto lumpCount = quakeFamily ? size_t(15) : size_t(19);
  const auto headerSize = quakeFamily ? size_t(4) : size_t(8);

  auto bytes = Bytes(headerSize + lumpCount * 8, 0);
  switch (contents.variant)
  {
  case BspVariant::Quake: {
    const auto version = int32_t(29);
    std::memcpy(bytes.data(), &version, sizeof(version));
    break;
  }
  case BspVariant::HalfLife: {
    const auto version = int32_t(30);
    std::memcpy(bytes.data(), &version, sizeof(version));
    break;
  }
  case BspVariant::Bsp2:
    std::memcpy(bytes.data(), "BSP2", 4);
    break;
  case BspVariant::Bsp2Rmq:
    std::memcpy(bytes.data(), "2PSB", 4);
    break;
  case BspVariant::Ibsp:
  case BspVariant::Qbism: {
    std::memcpy(bytes.data(), contents.variant == BspVariant::Ibsp ? "IBSP" : "QBSP", 4);
    const auto version = int32_t(38);
    std::memcpy(bytes.data() + 4, &version, sizeof(version));
    break;
  }
  }

  const auto addLump = [&](const size_t index, const Bytes& lump) {
    const auto offset = int32_t(bytes.size());
    const auto length = int32_t(lump.size());
    bytes.insert(bytes.end(), lump.begin(), lump.end());
    std::memcpy(bytes.data() + headerSize + index * 8, &offset, sizeof(offset));
    std::memcpy(bytes.data() + headerSize + index * 8 + 4, &length, sizeof(length));
  };

  const auto entityBytes = Bytes{entities.begin(), entities.end()};

  addLump(0, entityBytes);
  if (quakeFamily)
  {
    addLump(1, planes);
    addLump(2, materials);
    addLump(3, vertices);
    addLump(6, texInfo);
    addLump(7, faces);
    addLump(8, contents.lighting);
    addLump(12, edges);
    addLump(13, surfEdges);
    addLump(14, models);
  }
  else
  {
    addLump(1, planes);
    addLump(2, vertices);
    addLump(5, texInfo);
    addLump(6, faces);
    addLump(7, contents.lighting);
    addLump(11, edges);
    addLump(12, surfEdges);
    addLump(13, models);
  }

  if (!bspxLumps.empty())
  {
    while (bytes.size() % 4 != 0)
    {
      bytes.push_back(0);
    }

    const auto directoryOffset = bytes.size();
    appendName(bytes, "BSPX", 4);
    append(bytes, uint32_t(bspxLumps.size()));
    for (const auto& [name, lump] : bspxLumps)
    {
      appendName(bytes, name, 24);
      append(bytes, int32_t(0)); // patched below
      append(bytes, int32_t(lump.size()));
    }

    for (size_t i = 0; i < bspxLumps.size(); ++i)
    {
      const auto lumpOffset = int32_t(bytes.size());
      std::memcpy(
        bytes.data() + directoryOffset + 8 + i * 32 + 24,
        &lumpOffset,
        sizeof(lumpOffset));
      bytes.insert(bytes.end(), bspxLumps[i].second.begin(), bspxLumps[i].second.end());
    }
  }

  return bytes;
}

Result<LightmapPreview> load(
  const Bytes& bytes, const std::optional<Bytes>& litBytes = std::nullopt)
{
  const auto* begin = reinterpret_cast<const char*>(bytes.data());
  const auto reader = fs::Reader::from(begin, begin + bytes.size());

  if (!litBytes)
  {
    return loadLightmapPreview(reader);
  }

  const auto* litBegin = reinterpret_cast<const char*>(litBytes->data());
  return loadLightmapPreview(
    reader, fs::Reader::from(litBegin, litBegin + litBytes->size()));
}

Bytes solidLighting(const size_t luxelCount, const unsigned char value)
{
  return Bytes(luxelCount * 3, value);
}

Bytes solidGreyLighting(const size_t luxelCount, const unsigned char value)
{
  return Bytes(luxelCount, value);
}

Bytes litFile(const Bytes& lighting)
{
  auto result = Bytes{};
  appendName(result, "QLIT", 4);
  append(result, int32_t(1));
  result.insert(result.end(), lighting.begin(), lighting.end());
  return result;
}

/** The luxel of the atlas which the given vertex of the preview reads. */
const unsigned char* luxelAt(const LightmapPreview& preview, const size_t surfaceIndex)
{
  const auto& surface = preview.surfaces[surfaceIndex];
  const auto& atlas = preview.atlases[surface.atlasIndex];
  const auto& vertex = preview.vertices[surface.firstVertex];

  const auto luxel =
    vertex.lightmapUv * vm::vec2f{float(atlas.width), float(atlas.height)};
  return &atlas.rgb[(size_t(luxel.y()) * atlas.width + size_t(luxel.x())) * 3];
}

} // namespace

TEST_CASE("loadLightmapPreview")
{
  SECTION("rejects files which are not compiled maps")
  {
    auto contents = BspContents{};
    contents.lighting = solidLighting(4, 128);
    contents.decoupledLightmapSize = vm::vec<size_t, 2>{2, 2};

    auto bytes = buildBsp(contents);

    SECTION("wrong magic")
    {
      std::memcpy(bytes.data(), "IBSX", 4);
      CHECK(load(bytes).is_error());
    }

    SECTION("wrong version")
    {
      const auto version = int32_t(29);
      std::memcpy(bytes.data() + 4, &version, sizeof(version));
      CHECK(load(bytes).is_error());
    }

    SECTION("unknown version of the format of Quake")
    {
      contents.variant = BspVariant::Quake;
      auto quakeBytes = buildBsp(contents);

      const auto version = int32_t(31);
      std::memcpy(quakeBytes.data(), &version, sizeof(version));
      CHECK(load(quakeBytes).is_error());
    }
  }

  SECTION("rejects files which are damaged")
  {
    auto contents = BspContents{};
    contents.lighting = solidLighting(25, 100);
    auto bytes = buildBsp(contents);

    SECTION("a lump exceeds the file")
    {
      const auto length = int32_t(bytes.size());
      std::memcpy(bytes.data() + 8 + 7 * 8 + 4, &length, sizeof(length));
      CHECK(load(bytes).is_error());
    }

    SECTION("the file is truncated")
    {
      bytes.resize(bytes.size() / 2);
      CHECK(load(bytes).is_error());
    }

    SECTION("a face refers to a negative edge")
    {
      auto facesOffset = int32_t(0);
      std::memcpy(&facesOffset, bytes.data() + 8 + 6 * 8, sizeof(facesOffset));
      const auto firstSurfEdge = int32_t(-2);
      std::memcpy(bytes.data() + facesOffset + 8, &firstSurfEdge, sizeof(firstSurfEdge));
      CHECK(load(bytes).is_error());
    }
  }

  SECTION("shows faces whose decoupled lightmap is empty at full brightness")
  {
    auto contents = BspContents{};
    contents.lighting = solidLighting(4, 100);
    contents.decoupledLightmapSize = vm::vec<size_t, 2>{0, 2};

    auto result = load(buildBsp(contents));
    REQUIRE(result.is_success());

    const auto preview = std::move(result) | kdl::value();
    CHECK(luxelAt(preview, 0)[0] == 255);
    CHECK(preview.overflowSurfaceCount == 0);
  }

  SECTION("rejects files without lighting data")
  {
    auto contents = BspContents{};
    contents.decoupledLightmapSize = vm::vec<size_t, 2>{2, 2};

    CHECK(load(buildBsp(contents)).is_error());
  }

  SECTION("loads a face with a decoupled lightmap")
  {
    for (const auto variant : {BspVariant::Qbism, BspVariant::Ibsp})
    {
      auto contents = BspContents{};
      contents.variant = variant;
      contents.lighting = solidLighting(4, 100);
      contents.decoupledLightmapSize = vm::vec<size_t, 2>{2, 2};

      auto result = load(buildBsp(contents));
      REQUIRE(result.is_success());

      const auto preview = std::move(result) | kdl::value();

      REQUIRE(preview.surfaces.size() == 1);
      CHECK(preview.surfaces.front().materialName == "test_material");
      CHECK(preview.surfaces.front().atlasIndex == 0);
      CHECK(preview.surfaces.front().firstVertex == 0);
      CHECK(preview.surfaces.front().vertexCount == 4);

      REQUIRE(preview.atlases.size() == 1);
      CHECK(preview.overflowSurfaceCount == 0);

      REQUIRE(preview.vertices.size() == 4);
      CHECK(preview.vertices[0].position == vm::vec3f{0, 0, 0});
      CHECK(preview.vertices[1].position == vm::vec3f{64, 0, 0});
      CHECK(preview.vertices[2].position == vm::vec3f{64, 64, 0});
      CHECK(preview.vertices[3].position == vm::vec3f{0, 64, 0});

      CHECK(preview.vertices[0].normal == vm::vec3f{0, 0, 1});

      // the material coordinates are the projection of the vertices in texels
      CHECK(preview.vertices[0].uv == vm::vec2f{0, 0});
      CHECK(preview.vertices[2].uv == vm::vec2f{64, -64});

      // the lightmap coordinates address the atlas
      for (const auto& vertex : preview.vertices)
      {
        CHECK(vertex.lightmapUv.x() >= 0.0f);
        CHECK(vertex.lightmapUv.x() <= 1.0f);
        CHECK(vertex.lightmapUv.y() >= 0.0f);
        CHECK(vertex.lightmapUv.y() <= 1.0f);
      }

      // the corners of the quad map to the corners of its lightmap
      const auto& atlas = preview.atlases.front();
      const auto atlasSize = vm::vec2f{float(atlas.width), float(atlas.height)};
      const auto firstLuxel = preview.vertices[0].lightmapUv * atlasSize;
      const auto lastLuxel = preview.vertices[2].lightmapUv * atlasSize;
      CHECK(lastLuxel - firstLuxel == vm::approx{vm::vec2f{2, 2}});

      // the lightmap was copied into the atlas
      const auto luxelOffset =
        (size_t(firstLuxel.y()) * atlas.width + size_t(firstLuxel.x())) * 3;
      CHECK(atlas.rgb[luxelOffset] == 100);

      // the border of the lightmap was extended into the padding
      CHECK(atlas.rgb[luxelOffset - 3] == 100);
    }
  }

  SECTION("loads a face with a vanilla lightmap")
  {
    auto contents = BspContents{};
    // vanilla lightmaps use the material projection at 16 units per luxel, so the quad
    // needs a lightmap of 5 by 5 luxels
    contents.lighting = solidLighting(25, 60);

    auto result = load(buildBsp(contents));
    REQUIRE(result.is_success());

    const auto preview = std::move(result) | kdl::value();

    REQUIRE(preview.surfaces.size() == 1);
    REQUIRE(preview.vertices.size() == 4);

    const auto& atlas = preview.atlases.front();
    const auto atlasSize = vm::vec2f{float(atlas.width), float(atlas.height)};
    const auto firstLuxel = preview.vertices[0].lightmapUv * atlasSize;
    const auto lastLuxel = preview.vertices[2].lightmapUv * atlasSize;
    CHECK(lastLuxel - firstLuxel == vm::approx{vm::vec2f{4, -4}});

    CHECK(luxelAt(preview, 0)[0] == 60);
  }

  SECTION("loads the compiled maps of Quake")
  {
    for (const auto variant : {BspVariant::Quake, BspVariant::Bsp2, BspVariant::Bsp2Rmq})
    {
      auto contents = BspContents{};
      contents.variant = variant;
      // Quake bakes its light in shades of grey, one byte per luxel
      contents.lighting = solidGreyLighting(25, 60);

      auto result = load(buildBsp(contents));
      REQUIRE(result.is_success());

      const auto preview = std::move(result) | kdl::value();

      REQUIRE(preview.surfaces.size() == 1);
      // the name of the material comes from the miptex directory
      CHECK(preview.surfaces.front().materialName == "test_material");

      REQUIRE(preview.vertices.size() == 4);
      CHECK(preview.vertices[0].position == vm::vec3f{0, 0, 0});
      CHECK(preview.vertices[2].position == vm::vec3f{64, 64, 0});

      // the shades of grey are shown as grey
      const auto* luxel = luxelAt(preview, 0);
      CHECK(luxel[0] == 60);
      CHECK(luxel[1] == 60);
      CHECK(luxel[2] == 60);
    }
  }

  SECTION("loads the compiled maps of Half-Life, which bake their light in color")
  {
    auto contents = BspContents{};
    contents.variant = BspVariant::HalfLife;
    contents.lighting = Bytes(25 * 3);
    for (size_t i = 0; i < 25; ++i)
    {
      contents.lighting[i * 3 + 0] = 200;
      contents.lighting[i * 3 + 1] = 100;
      contents.lighting[i * 3 + 2] = 50;
    }

    auto result = load(buildBsp(contents));
    REQUIRE(result.is_success());

    const auto preview = std::move(result) | kdl::value();
    REQUIRE(preview.surfaces.size() == 1);

    const auto* luxel = luxelAt(preview, 0);
    CHECK(luxel[0] == 200);
    CHECK(luxel[1] == 100);
    CHECK(luxel[2] == 50);
  }

  SECTION("reads the colored lighting of a Quake map from its lit file")
  {
    auto contents = BspContents{};
    contents.variant = BspVariant::Quake;
    contents.lighting = solidGreyLighting(25, 60);

    auto coloredLighting = Bytes(25 * 3);
    for (size_t i = 0; i < 25; ++i)
    {
      coloredLighting[i * 3 + 0] = 210;
      coloredLighting[i * 3 + 1] = 120;
      coloredLighting[i * 3 + 2] = 30;
    }

    const auto bytes = buildBsp(contents);

    SECTION("from the lit file next to it")
    {
      auto result = load(bytes, litFile(coloredLighting));
      REQUIRE(result.is_success());

      const auto preview = std::move(result) | kdl::value();
      const auto* luxel = luxelAt(preview, 0);
      CHECK(luxel[0] == 210);
      CHECK(luxel[1] == 120);
      CHECK(luxel[2] == 30);
    }

    SECTION("from the RGBLIGHTING lump of the map itself")
    {
      contents.bspxLumps.emplace_back("RGBLIGHTING", coloredLighting);

      auto result = load(buildBsp(contents));
      REQUIRE(result.is_success());

      const auto preview = std::move(result) | kdl::value();
      const auto* luxel = luxelAt(preview, 0);
      CHECK(luxel[0] == 210);
      CHECK(luxel[1] == 120);
      CHECK(luxel[2] == 30);
    }

    SECTION("and falls back to the shades of grey if the lit file is not one")
    {
      auto brokenLitFile = litFile(coloredLighting);
      brokenLitFile[1] = 'X';

      auto result = load(bytes, brokenLitFile);
      REQUIRE(result.is_success());

      const auto preview = std::move(result) | kdl::value();
      CHECK(luxelAt(preview, 0)[0] == 60);
    }

    SECTION("and falls back to the shades of grey if the lit file is too short")
    {
      coloredLighting.resize(24 * 3);

      auto result = load(bytes, litFile(coloredLighting));
      REQUIRE(result.is_success());

      const auto preview = std::move(result) | kdl::value();
      CHECK(luxelAt(preview, 0)[0] == 60);
    }
  }

  SECTION("reads the lightmaps which a Quake map keeps in supplementary lumps")
  {
    // eight units per luxel rather than sixteen, so the quad needs 9 by 9 luxels
    auto shifts = Bytes{};
    append(shifts, static_cast<unsigned char>(3));

    auto offsets = Bytes{};
    append(offsets, int32_t(25));

    auto contents = BspContents{};
    contents.variant = BspVariant::Quake;
    // the vanilla lightmap comes first, and the finer one the compiler baked follows it
    contents.lighting = solidGreyLighting(25, 60);
    const auto supplementaryLighting = solidGreyLighting(81, 90);
    contents.lighting.insert(
      contents.lighting.end(),
      supplementaryLighting.begin(),
      supplementaryLighting.end());
    contents.bspxLumps.emplace_back("LMSHIFT", std::move(shifts));
    contents.bspxLumps.emplace_back("LMOFFSET", std::move(offsets));

    auto result = load(buildBsp(contents));
    REQUIRE(result.is_success());

    const auto preview = std::move(result) | kdl::value();
    REQUIRE(preview.vertices.size() == 4);

    // the quad is lit by the finer lightmap
    const auto& atlas = preview.atlases.front();
    const auto atlasSize = vm::vec2f{float(atlas.width), float(atlas.height)};
    const auto firstLuxel = preview.vertices[0].lightmapUv * atlasSize;
    const auto lastLuxel = preview.vertices[2].lightmapUv * atlasSize;
    CHECK(lastLuxel - firstLuxel == vm::approx{vm::vec2f{8, -8}});

    CHECK(luxelAt(preview, 0)[0] == 90);
  }

  SECTION("adds up the lightmaps of all styles")
  {
    auto contents = BspContents{};
    contents.styles = {0, 3, 255, 255};
    contents.decoupledLightmapSize = vm::vec<size_t, 2>{2, 2};
    contents.lighting = solidLighting(4, 40);
    const auto styledLighting = solidLighting(4, 70);
    contents.lighting.insert(
      contents.lighting.end(), styledLighting.begin(), styledLighting.end());

    auto result = load(buildBsp(contents));
    REQUIRE(result.is_success());

    const auto preview = std::move(result) | kdl::value();
    CHECK(luxelAt(preview, 0)[0] == 110);
  }

  SECTION("skips surfaces that the engine does not draw")
  {
    auto contents = BspContents{};
    contents.surfaceFlags = 0x80; // SURF_NODRAW
    contents.lighting = solidLighting(4, 100);
    contents.decoupledLightmapSize = vm::vec<size_t, 2>{2, 2};

    CHECK(load(buildBsp(contents)).is_error());

    SECTION("but keeps the special surfaces of Quake, whose flags mean something else")
    {
      contents.variant = BspVariant::Quake;
      contents.surfaceFlags = 0x80;
      contents.lighting = solidGreyLighting(25, 100);
      contents.decoupledLightmapSize = std::nullopt;

      auto result = load(buildBsp(contents));
      REQUIRE(result.is_success());

      const auto preview = std::move(result) | kdl::value();
      CHECK(preview.surfaces.size() == 1);
    }
  }

  SECTION("renders faces without a lightmap at full brightness")
  {
    auto contents = BspContents{};
    contents.styles = {255, 255, 255, 255};
    contents.lightOffset = -1;
    contents.lighting = solidLighting(4, 100);
    contents.decoupledLightmapSize = vm::vec<size_t, 2>{2, 2};

    auto result = load(buildBsp(contents));
    REQUIRE(result.is_success());

    const auto preview = std::move(result) | kdl::value();
    REQUIRE(preview.vertices.size() == 4);

    // all vertices share the reserved fullbright luxel
    for (const auto& vertex : preview.vertices)
    {
      CHECK(vertex.lightmapUv == preview.vertices[0].lightmapUv);
    }

    CHECK(luxelAt(preview, 0)[0] == 255);
    CHECK(preview.overflowSurfaceCount == 0);
  }

  SECTION("names the entity whose brushes a surface belongs to")
  {
    auto contents = BspContents{};
    contents.faceCount = 2;
    contents.entityClassname = "trigger_multiple";
    contents.lighting = solidLighting(25, 100);

    auto result = load(buildBsp(contents));
    REQUIRE(result.is_success());

    const auto preview = std::move(result) | kdl::value();

    REQUIRE(preview.surfaces.size() == 2);
    // the world holds the first face, and the trigger the second
    CHECK(preview.surfaces[0].entityClassname.empty());
    CHECK(preview.surfaces[1].entityClassname == "trigger_multiple");
  }

  SECTION("spreads the lightmaps over as many pages as they need")
  {
    auto contents = BspContents{};
    contents.faceCount = 2;
    contents.lighting = solidLighting(4, 100);
    // two lightmaps of this size share no page, and neither fits beside the other
    contents.decoupledLightmapSize = vm::vec<size_t, 2>{1100, 1100};

    auto result = load(buildBsp(contents));
    REQUIRE(result.is_success());

    const auto preview = std::move(result) | kdl::value();

    REQUIRE(preview.atlases.size() == 2);
    REQUIRE(preview.surfaces.size() == 2);
    CHECK(preview.surfaces[0].atlasIndex != preview.surfaces[1].atlasIndex);
    CHECK(preview.overflowSurfaceCount == 0);
  }

  SECTION("shows the faces whose lightmaps do not fit at full brightness")
  {
    auto contents = BspContents{};
    contents.lighting = solidLighting(4, 100);
    // wider than a page of the atlas, so this lightmap fits nowhere
    contents.decoupledLightmapSize = vm::vec<size_t, 2>{4096, 2};

    auto result = load(buildBsp(contents));
    REQUIRE(result.is_success());

    const auto preview = std::move(result) | kdl::value();

    REQUIRE(preview.surfaces.size() == 1);
    CHECK(preview.overflowSurfaceCount == 1);
    CHECK(luxelAt(preview, 0)[0] == 255);
  }
}

} // namespace tb::mdl
