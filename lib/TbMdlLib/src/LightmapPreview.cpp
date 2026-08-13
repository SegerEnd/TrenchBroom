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

#include "mdl/LightmapPreview.h"

#include "base/Macros.h"
#include "fs/DiskIO.h"
#include "fs/File.h"
#include "fs/PathInfo.h"
#include "fs/ReaderException.h"

#include "kd/path_utils.h"
#include "kd/result.h"
#include "kd/string_utils.h"

#include "vm/vec.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <numeric>
#include <optional>
#include <string>
#include <string_view>

namespace tb::mdl
{
namespace
{

/*
 * The compiled maps which carry baked lighting come in two families.
 *
 * The maps of Quake begin with their version number and hold fifteen lumps. Their
 * original format is version 29; the BSP2 and 2PSB extensions widen the indices of the
 * face, edge, node and leaf structures to 32 bits to lift its limits, and announce
 * themselves with a magic string in place of the version number. Half-Life uses the same
 * directory in its version 30, but stores its light in color rather than in shades of
 * grey.
 *
 * The maps of Quake 2 begin with the magic string "IBSP" and hold nineteen lumps. The
 * qbism variant widens the same indices and calls itself "QBSP". ericw-tools emits the
 * wide variants when it is invoked with -bsp2 or -qbism.
 */
enum class BspVariant
{
  Quake,
  Bsp2,
  Bsp2Rmq,
  HalfLife,
  Ibsp,
  Qbism,
};

/** Where a BSP file keeps the parts of itself which the lighting preview reads. */
struct BspLayout
{
  size_t headerSize;
  size_t lumpCount;
  size_t entitiesLump;
  size_t modelsLump;
  size_t modelSize;
  size_t planesLump;
  size_t verticesLump;
  size_t texInfoLump;
  size_t facesLump;
  size_t lightingLump;
  size_t edgesLump;
  size_t surfEdgesLump;
  /** The lump holding the names of the materials, if the texinfos don't carry them. */
  std::optional<size_t> materialsLump;
  size_t texInfoSize;
  /** Whether the faces and edges index the other lumps with 32 bits rather than 16. */
  bool wideIndices;
  /** Whether the lighting lump holds three bytes per luxel rather than one. */
  bool rgbLighting;
};

constexpr auto QuakeLayout = BspLayout{
  .headerSize = 4,
  .lumpCount = 15,
  .entitiesLump = 0,
  .modelsLump = 14,
  .modelSize = 64,
  .planesLump = 1,
  .verticesLump = 3,
  .texInfoLump = 6,
  .facesLump = 7,
  .lightingLump = 8,
  .edgesLump = 12,
  .surfEdgesLump = 13,
  .materialsLump = 2,
  .texInfoSize = 40,
  .wideIndices = false,
  .rgbLighting = false,
};

constexpr auto Quake2Layout = BspLayout{
  .headerSize = 8,
  .lumpCount = 19,
  .entitiesLump = 0,
  .modelsLump = 13,
  .modelSize = 48,
  .planesLump = 1,
  .verticesLump = 2,
  .texInfoLump = 5,
  .facesLump = 6,
  .lightingLump = 7,
  .edgesLump = 11,
  .surfEdgesLump = 12,
  .materialsLump = std::nullopt,
  .texInfoSize = 76,
  .wideIndices = false,
  .rgbLighting = true,
};

BspLayout layoutOf(const BspVariant variant)
{
  switch (variant)
  {
  case BspVariant::Quake:
    return QuakeLayout;
  case BspVariant::Bsp2:
  case BspVariant::Bsp2Rmq: {
    auto layout = QuakeLayout;
    layout.wideIndices = true;
    return layout;
  }
  case BspVariant::HalfLife: {
    auto layout = QuakeLayout;
    layout.rgbLighting = true;
    return layout;
  }
  case BspVariant::Ibsp:
    return Quake2Layout;
  case BspVariant::Qbism: {
    auto layout = Quake2Layout;
    layout.wideIndices = true;
    return layout;
  }
    switchDefault();
  }
}

/** Whether the given format belongs to the family of Quake rather than of Quake 2. */
bool isQuakeFamily(const BspVariant variant)
{
  return variant != BspVariant::Ibsp && variant != BspVariant::Qbism;
}

constexpr auto QuakeVersion = 29;
constexpr auto HalfLifeVersion = 30;
constexpr auto Quake2Version = 38;

constexpr size_t PlaneSize = 20;
constexpr size_t VertexSize = 12;
constexpr size_t SurfEdgeSize = 4;
constexpr size_t MaterialNameLength = 16;
constexpr size_t TexInfoNameLength = 32;

constexpr size_t NarrowFaceSize = 20;
constexpr size_t WideFaceSize = 28;
constexpr size_t NarrowEdgeSize = 4;
constexpr size_t WideEdgeSize = 8;

constexpr size_t BspxNameLength = 24;
constexpr size_t BspxEntrySize = 32;

constexpr size_t DecoupledLightmapSize = 40;

/** The header of a ".lit" file: the string "QLIT" followed by its version. */
constexpr size_t LitHeaderSize = 8;
constexpr auto LitVersion = 1;

/** Surfaces with this flag are not rendered by the Quake 2 engine. */
constexpr auto SurfaceFlagNoDraw = 0x80;

/** Terminates the style list of a face. */
constexpr auto NoLightmapStyle = 255;

/** World units per luxel of a vanilla lightmap. */
constexpr auto VanillaLuxelSize = 16.0f;

/** Bounds the luxel size which a supplementary lightmap can ask for. */
constexpr unsigned char MaxLuxelSizeShift = 16;

/** Padding around each lightmap in the atlas, to keep neighbors from bleeding in. */
constexpr size_t AtlasPadding = 1;

constexpr size_t MinAtlasWidth = 256;
/**
 * The largest page of the atlas. Kept well below the limit which the oldest hardware the
 * editor runs on guarantees, since a map needs as many pages as it needs.
 */
constexpr size_t MaxAtlasSize = 2048;
/** As many pages as the largest maps need, and few enough to bound the memory used. */
constexpr size_t MaxAtlasPages = 16;

struct Lump
{
  size_t offset = 0;
  size_t length = 0;
};

using Lumps = std::vector<Lump>;

struct TexInfo
{
  vm::vec3f uAxis;
  float uOffset = 0.0f;
  vm::vec3f vAxis;
  float vOffset = 0.0f;
  int flags = 0;
  std::string materialName;
};

struct Edge
{
  size_t vertexIndex1 = 0;
  size_t vertexIndex2 = 0;
};

struct Face
{
  size_t planeIndex = 0;
  bool flipped = false;
  size_t firstSurfEdge = 0;
  size_t surfEdgeCount = 0;
  size_t texInfoIndex = 0;
  std::array<unsigned char, 4> styles = {
    NoLightmapStyle, NoLightmapStyle, NoLightmapStyle, NoLightmapStyle};
  int lightOffset = -1;
};

/** An entry of the BSPX DECOUPLED_LM lump, which unties lightmap UVs from material UVs.
 */
struct DecoupledLightmap
{
  size_t width = 0;
  size_t height = 0;
  int lightOffset = -1;
  vm::vec3f uAxis;
  float uOffset = 0.0f;
  vm::vec3f vAxis;
  float vOffset = 0.0f;
};

/** The projected lightmap of a face, before it is packed into the atlas. */
struct FaceLightmap
{
  std::vector<vm::vec3f> positions;
  std::vector<vm::vec2f> uv;
  std::vector<vm::vec2f> luxelCoords;
  vm::vec3f normal;
  std::string materialName;
  std::string entityClassname;
  size_t width = 0;
  size_t height = 0;
  int lightOffset = -1;
  std::array<unsigned char, 4> styles = {
    NoLightmapStyle, NoLightmapStyle, NoLightmapStyle, NoLightmapStyle};
};

std::optional<BspVariant> readBspVariant(fs::Reader& reader)
{
  if (!reader.canRead(Quake2Layout.headerSize))
  {
    return std::nullopt;
  }

  const auto magic = reader.readString(4);
  if (magic == "IBSP" || magic == "QBSP")
  {
    return reader.readInt<int32_t>() == Quake2Version
             ? std::optional{magic == "IBSP" ? BspVariant::Ibsp : BspVariant::Qbism}
             : std::nullopt;
  }

  if (magic == "BSP2")
  {
    return BspVariant::Bsp2;
  }

  if (magic == "2PSB")
  {
    return BspVariant::Bsp2Rmq;
  }

  // the formats which Quake and Half-Life ship begin with their version number rather
  // than with a magic string
  reader.seekFromBegin(0);
  switch (reader.readInt<int32_t>())
  {
  case QuakeVersion:
    return BspVariant::Quake;
  case HalfLifeVersion:
    return BspVariant::HalfLife;
  default:
    return std::nullopt;
  }
}

Lumps parseLumps(fs::Reader reader, const BspLayout& layout)
{
  auto result = Lumps(layout.lumpCount);
  reader.seekFromBegin(layout.headerSize);
  for (auto& lump : result)
  {
    const auto offset = reader.readInt<int32_t>();
    const auto length = reader.readInt<int32_t>();
    if (offset >= 0 && length >= 0)
    {
      lump = Lump{size_t(offset), size_t(length)};
    }
  }
  return result;
}

fs::Reader lumpReader(const fs::Reader& reader, const Lump& lump)
{
  return reader.subReaderFromBegin(lump.offset, lump.length);
}

std::vector<vm::vec3f> parsePlaneNormals(fs::Reader reader, const size_t count)
{
  auto result = std::vector<vm::vec3f>(count);
  for (size_t i = 0; i < count; ++i)
  {
    result[i] = reader.readVec<float, 3>();
    reader.seekForward(PlaneSize - 3 * sizeof(float));
  }
  return result;
}

std::vector<vm::vec3f> parseVertices(fs::Reader reader, const size_t count)
{
  auto result = std::vector<vm::vec3f>(count);
  for (size_t i = 0; i < count; ++i)
  {
    result[i] = reader.readVec<float, 3>();
  }
  return result;
}

std::vector<Edge> parseEdges(
  fs::Reader reader, const size_t count, const bool wideIndices)
{
  auto result = std::vector<Edge>(count);
  for (size_t i = 0; i < count; ++i)
  {
    result[i].vertexIndex1 =
      wideIndices ? reader.readSize<uint32_t>() : reader.readSize<uint16_t>();
    result[i].vertexIndex2 =
      wideIndices ? reader.readSize<uint32_t>() : reader.readSize<uint16_t>();
  }
  return result;
}

std::vector<int> parseSurfEdges(fs::Reader reader, const size_t count)
{
  auto result = std::vector<int>(count);
  for (size_t i = 0; i < count; ++i)
  {
    result[i] = reader.readInt<int32_t>();
  }
  return result;
}

/**
 * Maps every face of a compiled map to the model which holds it. Model 0 holds the world,
 * and the brushes of every brush entity are a model of their own.
 */
std::vector<size_t> parseFaceModels(
  fs::Reader reader,
  const size_t modelCount,
  const size_t modelSize,
  const size_t faceCount)
{
  auto result = std::vector<size_t>(faceCount, 0);
  for (size_t modelIndex = 0; modelIndex < modelCount; ++modelIndex)
  {
    // the two formats describe their models differently, but both end them with the
    // range of faces the model is made of
    reader.seekFromBegin(modelIndex * modelSize + modelSize - 2 * sizeof(int32_t));
    const auto firstFace = reader.readSize<int32_t>();
    const auto modelFaceCount = reader.readSize<int32_t>();

    for (size_t i = 0; i < modelFaceCount && firstFace + i < faceCount; ++i)
    {
      result[firstFace + i] = modelIndex;
    }
  }
  return result;
}

/**
 * Reads the classname of every entity whose brushes a compiled map keeps in a model of
 * its own, indexed by that model. The entities are stored as blocks of quoted key value
 * pairs, and the brushes of an entity live in the model which its "model" property names.
 */
std::vector<std::string> parseModelClassnames(
  const std::vector<unsigned char>& entities, const size_t modelCount)
{
  const auto text =
    std::string_view{reinterpret_cast<const char*>(entities.data()), entities.size()};

  auto result = std::vector<std::string>(modelCount);
  auto classname = std::string_view{};
  auto modelIndex = std::optional<size_t>{};
  auto key = std::optional<std::string_view>{};

  for (size_t i = 0; i < text.size(); ++i)
  {
    if (text[i] == '{')
    {
      classname = {};
      modelIndex = std::nullopt;
      key = std::nullopt;
    }
    else if (text[i] == '}')
    {
      if (modelIndex && *modelIndex < result.size())
      {
        result[*modelIndex] = classname;
      }
    }
    else if (text[i] == '"')
    {
      const auto end = text.find('"', i + 1);
      if (end == std::string_view::npos)
      {
        break;
      }

      const auto token = text.substr(i + 1, end - i - 1);
      i = end;

      if (!key)
      {
        key = token;
      }
      else
      {
        if (*key == "classname")
        {
          classname = token;
        }
        else if (*key == "model" && token.size() > 1 && token.front() == '*')
        {
          modelIndex = kdl::str_to_size(token.substr(1));
        }
        key = std::nullopt;
      }
    }
  }

  return result;
}

/**
 * Reads the names of the materials from the miptex directory of a map of Quake or
 * Half-Life, whose texinfos refer to their materials by index.
 */
std::vector<std::string> parseMaterialNames(fs::Reader reader)
{
  if (!reader.canRead(sizeof(uint32_t)))
  {
    return {};
  }

  const auto count = reader.readSize<uint32_t>();
  if (!reader.canRead(count * sizeof(int32_t)))
  {
    return {};
  }

  auto offsets = std::vector<int32_t>(count);
  for (auto& offset : offsets)
  {
    offset = reader.readInt<int32_t>();
  }

  auto result = std::vector<std::string>(count);
  for (size_t i = 0; i < count; ++i)
  {
    // the compilers leave out the materials which they could not find
    if (offsets[i] >= 0 && size_t(offsets[i]) + MaterialNameLength <= reader.size())
    {
      reader.seekFromBegin(size_t(offsets[i]));
      result[i] = reader.readString(MaterialNameLength);
    }
  }
  return result;
}

std::vector<TexInfo> parseTexInfos(
  fs::Reader reader,
  const size_t count,
  const BspLayout& layout,
  const std::vector<std::string>& materialNames)
{
  auto result = std::vector<TexInfo>(count);
  for (size_t i = 0; i < count; ++i)
  {
    result[i].uAxis = reader.readVec<float, 3>();
    result[i].uOffset = reader.readFloat<float>();
    result[i].vAxis = reader.readVec<float, 3>();
    result[i].vOffset = reader.readFloat<float>();

    if (layout.materialsLump)
    {
      const auto materialIndex = reader.readSize<int32_t>();
      if (materialIndex < materialNames.size())
      {
        result[i].materialName = materialNames[materialIndex];
      }
      result[i].flags = reader.readInt<int32_t>();
    }
    else
    {
      result[i].flags = reader.readInt<int32_t>();
      reader.seekForward(sizeof(int32_t)); // value
      result[i].materialName = reader.readString(TexInfoNameLength);
      reader.seekForward(sizeof(int32_t)); // next texinfo
    }
  }
  return result;
}

std::vector<Face> parseFaces(
  fs::Reader reader, const size_t count, const bool wideIndices)
{
  auto result = std::vector<Face>(count);
  for (size_t i = 0; i < count; ++i)
  {
    result[i].planeIndex =
      wideIndices ? reader.readSize<uint32_t>() : reader.readSize<uint16_t>();
    result[i].flipped =
      (wideIndices ? reader.readInt<int32_t>() : reader.readInt<int16_t>()) != 0;
    result[i].firstSurfEdge = reader.readSize<int32_t>();
    result[i].surfEdgeCount =
      wideIndices ? reader.readSize<int32_t>() : reader.readSize<uint16_t>();
    result[i].texInfoIndex =
      wideIndices ? reader.readSize<int32_t>() : reader.readSize<uint16_t>();
    for (auto& style : result[i].styles)
    {
      style = reader.readUnsignedChar<unsigned char>();
    }
    result[i].lightOffset = reader.readInt<int32_t>();
  }
  return result;
}

/**
 * Returns the contents of the BSPX lump with the given name, if the given BSP file
 * contains one. The BSPX directory follows the regular lump data, aligned to four bytes.
 */
std::optional<fs::Reader> findBspxLump(
  const fs::Reader& reader,
  const Lumps& lumps,
  const BspLayout& layout,
  const std::string& name)
{
  const auto lumpsEnd = std::accumulate(
    lumps.begin(), lumps.end(), layout.headerSize, [](const auto end, const auto& lump) {
      return std::max(end, lump.offset + lump.length);
    });

  const auto directoryOffset = (lumpsEnd + 3u) & ~size_t(3);
  if (directoryOffset + 8 > reader.size())
  {
    return std::nullopt;
  }

  auto directoryReader = reader.subReaderFromBegin(directoryOffset);
  if (directoryReader.readString(4) != "BSPX")
  {
    return std::nullopt;
  }

  const auto entryCount = directoryReader.readSize<uint32_t>();
  for (size_t i = 0; i < entryCount; ++i)
  {
    if (!directoryReader.canRead(BspxEntrySize))
    {
      return std::nullopt;
    }

    const auto entryName = directoryReader.readString(BspxNameLength);
    const auto offset = directoryReader.readInt<int32_t>();
    const auto length = directoryReader.readInt<int32_t>();

    if (entryName == name && offset >= 0 && length >= 0)
    {
      return reader.subReaderFromBegin(size_t(offset), size_t(length));
    }
  }

  return std::nullopt;
}

std::vector<DecoupledLightmap> parseDecoupledLightmaps(fs::Reader reader)
{
  const auto count = reader.size() / DecoupledLightmapSize;

  auto result = std::vector<DecoupledLightmap>(count);
  for (size_t i = 0; i < count; ++i)
  {
    result[i].width = reader.readSize<uint16_t>();
    result[i].height = reader.readSize<uint16_t>();
    result[i].lightOffset = reader.readInt<int32_t>();
    result[i].uAxis = reader.readVec<float, 3>();
    // FTE and ericw-tools store the projection offsets shifted by half a luxel
    result[i].uOffset = reader.readFloat<float>() + 0.5f;
    result[i].vAxis = reader.readVec<float, 3>();
    result[i].vOffset = reader.readFloat<float>() + 0.5f;
  }
  return result;
}

/**
 * The lightmaps which a compiler baked at a scale of its own, in the BSPX lumps which
 * carry what the face structures of Quake have no room for: the size of the luxels of a
 * face in LMSHIFT, where its lightmap begins in LMOFFSET, and the styles which lit it in
 * LMSTYLE. Only LMSHIFT is written every time; the others are left out where the face
 * structures already say the same thing.
 *
 * These lumps are the older way of untying the resolution of the lighting of a face from
 * its material. DECOUPLED_LM replaces all three, and takes precedence where both are
 * present.
 */
struct SupplementaryLightmaps
{
  std::vector<unsigned char> shifts;
  std::vector<int> lightOffsets;
  std::vector<std::array<unsigned char, 4>> styles;
};

std::optional<SupplementaryLightmaps> parseSupplementaryLightmaps(
  const fs::Reader& reader,
  const Lumps& lumps,
  const BspLayout& layout,
  const size_t faceCount)
{
  const auto shiftLump = findBspxLump(reader, lumps, layout, "LMSHIFT");
  if (!shiftLump || shiftLump->size() < faceCount || faceCount == 0)
  {
    return std::nullopt;
  }

  // sixteen bit styles are written for the faces which more lights reach than the styles
  // of a face can name, and they describe lightmaps which are not read here
  if (findBspxLump(reader, lumps, layout, "LMSTYLE16"))
  {
    return std::nullopt;
  }

  auto result = SupplementaryLightmaps{};

  auto shiftReader = *shiftLump;
  result.shifts.resize(faceCount);
  for (auto& shift : result.shifts)
  {
    shift = shiftReader.readUnsignedChar<unsigned char>();
  }

  if (const auto offsetLump = findBspxLump(reader, lumps, layout, "LMOFFSET");
      offsetLump && offsetLump->size() >= faceCount * sizeof(int32_t))
  {
    auto offsetReader = *offsetLump;
    result.lightOffsets.resize(faceCount);
    for (auto& lightOffset : result.lightOffsets)
    {
      lightOffset = offsetReader.readInt<int32_t>();
    }
  }

  if (const auto styleLump = findBspxLump(reader, lumps, layout, "LMSTYLE"))
  {
    // a face is lit by as many styles as the lump has room for, and the styles of one
    // are read only as far as a face structure could hold them
    if (const auto stylesPerFace = styleLump->size() / faceCount; stylesPerFace > 0)
    {
      auto styleReader = *styleLump;
      result.styles.resize(
        faceCount, {NoLightmapStyle, NoLightmapStyle, NoLightmapStyle, NoLightmapStyle});

      for (auto& styles : result.styles)
      {
        for (size_t i = 0; i < stylesPerFace; ++i)
        {
          const auto style = styleReader.readUnsignedChar<unsigned char>();
          if (i < styles.size())
          {
            styles[i] = style;
          }
        }
      }
    }
  }

  return result;
}

/** The light which a compiler baked, as three bytes per luxel. */
struct Lighting
{
  std::vector<unsigned char> rgb;
  /** What the light offset of a face must be multiplied by to index the light. */
  size_t offsetScale = 1;
};

std::vector<unsigned char> readLump(const fs::Reader& reader, const Lump& lump)
{
  auto result = std::vector<unsigned char>(lump.length);
  lumpReader(reader, lump).read(reinterpret_cast<char*>(result.data()), result.size());
  return result;
}

/**
 * Reads the colored light of a ".lit" file, which holds one triple of bytes for every
 * shade of grey in the map it belongs to, in the same order.
 */
std::optional<std::vector<unsigned char>> parseLitFile(
  fs::Reader reader, const size_t luxelCount)
{
  if (
    !reader.canRead(LitHeaderSize) || reader.readString(4) != "QLIT"
    || reader.readInt<int32_t>() != LitVersion || !reader.canRead(luxelCount * 3))
  {
    return std::nullopt;
  }

  auto result = std::vector<unsigned char>(luxelCount * 3);
  reader.read(reinterpret_cast<char*>(result.data()), result.size());
  return result;
}

/**
 * Reads the light which the compiler baked into the given map, from wherever the format
 * of the map keeps it.
 */
Lighting parseLighting(
  const fs::Reader& reader,
  const Lumps& lumps,
  const BspLayout& layout,
  const std::optional<fs::Reader>& litReader)
{
  const auto& lightingLump = lumps[layout.lightingLump];

  // Quake 2 and Half-Life bake their light in color, and their faces point into it by
  // byte
  if (layout.rgbLighting)
  {
    return Lighting{readLump(reader, lightingLump), 1};
  }

  // Quake bakes its light in shades of grey, and its faces count luxels rather than
  // bytes. The compilers put the color of the light which they bake next to the map in a
  // ".lit" file, or into the map itself, one triple of bytes per shade of grey.
  const auto rgbLightingLump = findBspxLump(reader, lumps, layout, "RGBLIGHTING");
  const auto luxelCount = lightingLump.length > 0 ? lightingLump.length
                          : rgbLightingLump       ? rgbLightingLump->size() / 3
                                                  : 0;
  if (luxelCount == 0)
  {
    return Lighting{{}, 3};
  }

  if (litReader)
  {
    if (auto litLighting = parseLitFile(*litReader, luxelCount))
    {
      return Lighting{std::move(*litLighting), 3};
    }
  }

  if (rgbLightingLump && rgbLightingLump->size() >= luxelCount * 3)
  {
    auto rgbLighting = std::vector<unsigned char>(luxelCount * 3);
    auto rgbLightingReader = *rgbLightingLump;
    rgbLightingReader.read(
      reinterpret_cast<char*>(rgbLighting.data()), rgbLighting.size());
    return Lighting{std::move(rgbLighting), 3};
  }

  const auto greyLighting = readLump(reader, lightingLump);
  auto rgbLighting = std::vector<unsigned char>(greyLighting.size() * 3);
  for (size_t i = 0; i < greyLighting.size(); ++i)
  {
    rgbLighting[i * 3 + 0] = greyLighting[i];
    rgbLighting[i * 3 + 1] = greyLighting[i];
    rgbLighting[i * 3 + 2] = greyLighting[i];
  }
  return Lighting{std::move(rgbLighting), 3};
}

vm::vec2f project(
  const vm::vec3f& position,
  const vm::vec3f& uAxis,
  const float uOffset,
  const vm::vec3f& vAxis,
  const float vOffset)
{
  return vm::vec2f{
    vm::dot(position, uAxis) + uOffset,
    vm::dot(position, vAxis) + vOffset,
  };
}

/**
 * Computes the size of a lightmap which is spaced along the material projection of its
 * face, and shifts the given luxel coordinates into it. Vanilla lightmaps place a luxel
 * every 16 texels; the compilers space them more finely when they are asked to.
 */
std::pair<size_t, size_t> snapLuxelCoords(
  std::vector<vm::vec2f>& luxelCoords, const float luxelSize)
{
  auto min = luxelCoords.front();
  auto max = luxelCoords.front();
  for (const auto& luxelCoord : luxelCoords)
  {
    min = vm::min(min, luxelCoord);
    max = vm::max(max, luxelCoord);
  }

  const auto minLuxel = vm::floor(min / luxelSize);
  const auto maxLuxel = vm::ceil(max / luxelSize);

  for (auto& luxelCoord : luxelCoords)
  {
    luxelCoord = (luxelCoord - minLuxel * luxelSize) / luxelSize + vm::vec2f{0.5f, 0.5f};
  }

  return {
    size_t(maxLuxel.x() - minLuxel.x()) + 1,
    size_t(maxLuxel.y() - minLuxel.y()) + 1,
  };
}

struct AtlasPosition
{
  size_t page = 0;
  size_t x = 0;
  size_t y = 0;
};

/**
 * Packs rectangles into rows of a fixed width, tallest first, and begins another page
 * whenever the page it is filling has run out of rows.
 */
class ShelfPacker
{
private:
  size_t m_width;
  size_t m_maxHeight;
  size_t m_maxPages;
  size_t m_x = 0;
  size_t m_shelfY = 0;
  size_t m_shelfHeight = 0;
  std::vector<size_t> m_pageHeights = {0};

public:
  ShelfPacker(const size_t width, const size_t maxHeight, const size_t maxPages)
    : m_width{width}
    , m_maxHeight{maxHeight}
    , m_maxPages{maxPages}
  {
  }

  std::optional<AtlasPosition> insert(const size_t width, const size_t height)
  {
    if (width > m_width || height > m_maxHeight)
    {
      return std::nullopt;
    }

    if (m_x + width > m_width)
    {
      m_x = 0;
      m_shelfY += m_shelfHeight;
      m_shelfHeight = 0;
    }

    if (m_shelfY + height > m_maxHeight)
    {
      if (m_pageHeights.size() == m_maxPages)
      {
        return std::nullopt;
      }

      m_pageHeights.push_back(0);
      m_x = 0;
      m_shelfY = 0;
      m_shelfHeight = 0;
    }

    const auto position = AtlasPosition{m_pageHeights.size() - 1, m_x, m_shelfY};
    m_x += width;
    m_shelfHeight = std::max(m_shelfHeight, height);
    m_pageHeights.back() = std::max(m_pageHeights.back(), m_shelfY + height);

    return position;
  }

  /** The height every page was filled to, which is one entry per page. */
  const std::vector<size_t>& pageHeights() const { return m_pageHeights; }
};

size_t nextPowerOfTwo(const size_t value)
{
  auto result = size_t(1);
  while (result < value)
  {
    result *= 2;
  }
  return result;
}

/**
 * Adds up the lightmaps of all styles of a face. Faces lit by switchable or animated
 * lights store one lightmap per style; showing their sum previews the map with all lights
 * turned on.
 */
std::vector<unsigned char> readLightmap(
  const Lighting& lighting,
  const int lightOffset,
  const std::array<unsigned char, 4>& styles,
  const size_t luxelCount)
{
  auto result = std::vector<unsigned char>(luxelCount * 3, 0);
  if (lightOffset < 0)
  {
    return result;
  }

  for (size_t style = 0; style < styles.size(); ++style)
  {
    if (styles[style] == NoLightmapStyle)
    {
      break;
    }

    const auto offset =
      size_t(lightOffset) * lighting.offsetScale + style * luxelCount * 3;
    if (offset + luxelCount * 3 > lighting.rgb.size())
    {
      break;
    }

    for (size_t i = 0; i < luxelCount * 3; ++i)
    {
      result[i] = static_cast<unsigned char>(
        std::min(255, int(result[i]) + int(lighting.rgb[offset + i])));
    }
  }

  return result;
}

/**
 * Copies a lightmap into the atlas at the given position, extending its border pixels
 * into the surrounding padding.
 */
void blitLightmap(
  LightmapPreviewAtlas& atlas,
  const std::vector<unsigned char>& lightmap,
  const size_t lightmapWidth,
  const size_t lightmapHeight,
  const AtlasPosition& position)
{
  const auto paddedWidth = lightmapWidth + 2 * AtlasPadding;
  const auto paddedHeight = lightmapHeight + 2 * AtlasPadding;

  for (size_t y = 0; y < paddedHeight; ++y)
  {
    const auto sourceY =
      std::min(lightmapHeight - 1, size_t(std::max(int(y) - int(AtlasPadding), 0)));
    for (size_t x = 0; x < paddedWidth; ++x)
    {
      const auto sourceX =
        std::min(lightmapWidth - 1, size_t(std::max(int(x) - int(AtlasPadding), 0)));

      const auto source = (sourceY * lightmapWidth + sourceX) * 3;
      const auto target = ((position.y + y) * atlas.width + (position.x + x)) * 3;

      atlas.rgb[target + 0] = lightmap[source + 0];
      atlas.rgb[target + 1] = lightmap[source + 1];
      atlas.rgb[target + 2] = lightmap[source + 2];
    }
  }
}

} // namespace

bool canLoadLightmapPreview(const std::filesystem::path& path, fs::Reader reader)
{
  return kdl::path_has_extension(kdl::path_to_lower(path), ".bsp")
         && readBspVariant(reader) != std::nullopt;
}

bool canLoadLightmapPreview(const std::filesystem::path& path)
{
  return fs::Disk::openFile(path) | kdl::transform([&](const auto& file) {
           return canLoadLightmapPreview(path, file->reader());
         })
         | kdl::transform_error([](const auto&) { return false; }) | kdl::value();
}

Result<LightmapPreview> loadLightmapPreview(
  fs::Reader reader, std::optional<fs::Reader> litReader)
{
  try
  {
    auto headerReader = reader;
    const auto variant = readBspVariant(headerReader);
    if (!variant)
    {
      return Error{
        "Unsupported BSP format: only the compiled maps of Quake, Half-Life, Quake 2 and "
        "qbism can be previewed"};
    }

    const auto layout = layoutOf(*variant);
    const auto lumps = parseLumps(reader, layout);

    const auto lighting = parseLighting(reader, lumps, layout, litReader);
    if (lighting.rgb.empty())
    {
      return Error{"BSP file contains no lighting data, run the light compiler first"};
    }

    const auto faceSize = layout.wideIndices ? WideFaceSize : NarrowFaceSize;
    const auto edgeSize = layout.wideIndices ? WideEdgeSize : NarrowEdgeSize;

    const auto planeNormals = parsePlaneNormals(
      lumpReader(reader, lumps[layout.planesLump]),
      lumps[layout.planesLump].length / PlaneSize);
    const auto vertices = parseVertices(
      lumpReader(reader, lumps[layout.verticesLump]),
      lumps[layout.verticesLump].length / VertexSize);
    const auto edges = parseEdges(
      lumpReader(reader, lumps[layout.edgesLump]),
      lumps[layout.edgesLump].length / edgeSize,
      layout.wideIndices);
    const auto surfEdges = parseSurfEdges(
      lumpReader(reader, lumps[layout.surfEdgesLump]),
      lumps[layout.surfEdgesLump].length / SurfEdgeSize);
    const auto materialNames =
      layout.materialsLump
        ? parseMaterialNames(lumpReader(reader, lumps[*layout.materialsLump]))
        : std::vector<std::string>{};
    const auto texInfos = parseTexInfos(
      lumpReader(reader, lumps[layout.texInfoLump]),
      lumps[layout.texInfoLump].length / layout.texInfoSize,
      layout,
      materialNames);
    const auto faces = parseFaces(
      lumpReader(reader, lumps[layout.facesLump]),
      lumps[layout.facesLump].length / faceSize,
      layout.wideIndices);

    // the editor draws the brushes of some entities see-through, and knows them by their
    // classname, which the compiled map keeps apart from the faces they are made of
    const auto modelCount = lumps[layout.modelsLump].length / layout.modelSize;
    const auto faceModels = parseFaceModels(
      lumpReader(reader, lumps[layout.modelsLump]),
      modelCount,
      layout.modelSize,
      faces.size());
    const auto modelClassnames =
      parseModelClassnames(readLump(reader, lumps[layout.entitiesLump]), modelCount);

    auto decoupledLightmaps = std::optional<std::vector<DecoupledLightmap>>{};
    if (
      const auto decoupledLightmapLump =
        findBspxLump(reader, lumps, layout, "DECOUPLED_LM"))
    {
      decoupledLightmaps = parseDecoupledLightmaps(*decoupledLightmapLump);
    }

    const auto supplementaryLightmaps =
      parseSupplementaryLightmaps(reader, lumps, layout, faces.size());

    // the flag which hides a surface belongs to Quake 2; the flags of Quake say something
    // else entirely
    const auto hidesSurfaces = !isQuakeFamily(*variant);

    // project every face onto its lightmap
    auto faceLightmaps = std::vector<FaceLightmap>{};
    faceLightmaps.reserve(faces.size());

    for (size_t faceIndex = 0; faceIndex < faces.size(); ++faceIndex)
    {
      const auto& face = faces[faceIndex];
      if (
        face.surfEdgeCount < 3 || face.texInfoIndex >= texInfos.size()
        || face.planeIndex >= planeNormals.size()
        || face.firstSurfEdge + face.surfEdgeCount > surfEdges.size())
      {
        continue;
      }

      const auto& texInfo = texInfos[face.texInfoIndex];
      if (hidesSurfaces && (texInfo.flags & SurfaceFlagNoDraw))
      {
        continue;
      }

      auto faceLightmap = FaceLightmap{};
      faceLightmap.materialName = texInfo.materialName;
      if (const auto model = faceModels[faceIndex]; model < modelClassnames.size())
      {
        faceLightmap.entityClassname = modelClassnames[model];
      }
      faceLightmap.normal =
        face.flipped ? -planeNormals[face.planeIndex] : planeNormals[face.planeIndex];
      faceLightmap.styles = face.styles;

      auto valid = true;
      for (size_t i = 0; i < face.surfEdgeCount && valid; ++i)
      {
        const auto surfEdge = surfEdges[face.firstSurfEdge + i];
        const auto edgeIndex = size_t(std::abs(surfEdge));
        if (edgeIndex >= edges.size())
        {
          valid = false;
          break;
        }

        const auto& edge = edges[edgeIndex];
        const auto vertexIndex = surfEdge < 0 ? edge.vertexIndex2 : edge.vertexIndex1;
        if (vertexIndex >= vertices.size())
        {
          valid = false;
          break;
        }

        const auto& position = vertices[vertexIndex];
        faceLightmap.positions.push_back(position);
        faceLightmap.uv.push_back(project(
          position, texInfo.uAxis, texInfo.uOffset, texInfo.vAxis, texInfo.vOffset));
      }

      if (!valid)
      {
        continue;
      }

      const auto* decoupledLightmap =
        decoupledLightmaps && faceIndex < decoupledLightmaps->size()
          ? &(*decoupledLightmaps)[faceIndex]
          : nullptr;

      if (decoupledLightmap && decoupledLightmap->lightOffset >= 0)
      {
        for (const auto& position : faceLightmap.positions)
        {
          faceLightmap.luxelCoords.push_back(project(
            position,
            decoupledLightmap->uAxis,
            decoupledLightmap->uOffset,
            decoupledLightmap->vAxis,
            decoupledLightmap->vOffset));
        }
        faceLightmap.width = decoupledLightmap->width;
        faceLightmap.height = decoupledLightmap->height;
        faceLightmap.lightOffset = decoupledLightmap->lightOffset;
      }
      else if (!decoupledLightmap)
      {
        // where the compiler baked at a scale of its own, the lightmap of the face is
        // the one its supplementary data describes rather than the vanilla one
        const auto* supplementary =
          supplementaryLightmaps && faceIndex < supplementaryLightmaps->shifts.size()
            ? &*supplementaryLightmaps
            : nullptr;

        const auto lightOffset =
          supplementary && faceIndex < supplementary->lightOffsets.size()
            ? supplementary->lightOffsets[faceIndex]
            : face.lightOffset;

        if (lightOffset >= 0)
        {
          const auto luxelSize =
            supplementary ? float(
                              size_t(1) << std::min(
                                supplementary->shifts[faceIndex], MaxLuxelSizeShift))
                          : VanillaLuxelSize;

          faceLightmap.luxelCoords = faceLightmap.uv;
          const auto [width, height] =
            snapLuxelCoords(faceLightmap.luxelCoords, luxelSize);
          faceLightmap.width = width;
          faceLightmap.height = height;
          faceLightmap.lightOffset = lightOffset;

          if (supplementary && faceIndex < supplementary->styles.size())
          {
            faceLightmap.styles = supplementary->styles[faceIndex];
          }
        }
      }

      faceLightmaps.push_back(std::move(faceLightmap));
    }

    if (faceLightmaps.empty())
    {
      return Error{"BSP file contains no visible faces"};
    }

    // pack the lightmaps into an atlas, tallest first
    auto packOrder = std::vector<size_t>(faceLightmaps.size());
    std::iota(packOrder.begin(), packOrder.end(), 0);
    std::sort(packOrder.begin(), packOrder.end(), [&](const auto lhs, const auto rhs) {
      return faceLightmaps[lhs].height > faceLightmaps[rhs].height;
    });

    auto atlasWidth = MinAtlasWidth;
    auto totalArea = size_t(0);
    for (const auto& faceLightmap : faceLightmaps)
    {
      const auto paddedWidth = faceLightmap.width + 2 * AtlasPadding;
      totalArea += paddedWidth * (faceLightmap.height + 2 * AtlasPadding);
      atlasWidth = std::max(atlasWidth, nextPowerOfTwo(paddedWidth));
    }
    while (atlasWidth < MaxAtlasSize && atlasWidth * atlasWidth < totalArea)
    {
      atlasWidth *= 2;
    }
    atlasWidth = std::min(atlasWidth, MaxAtlasSize);

    auto packer = ShelfPacker{atlasWidth, MaxAtlasSize, MaxAtlasPages};

    // reserve a white pixel for faces without lightmaps, e.g. sky or trigger surfaces
    const auto fullbrightPosition =
      packer.insert(1 + 2 * AtlasPadding, 1 + 2 * AtlasPadding);
    auto positions = std::vector<std::optional<AtlasPosition>>(faceLightmaps.size());

    for (const auto faceIndex : packOrder)
    {
      const auto& faceLightmap = faceLightmaps[faceIndex];
      if (faceLightmap.lightOffset >= 0)
      {
        positions[faceIndex] = packer.insert(
          faceLightmap.width + 2 * AtlasPadding, faceLightmap.height + 2 * AtlasPadding);
      }
    }

    auto preview = LightmapPreview{};
    for (const auto pageHeight : packer.pageHeights())
    {
      const auto atlasHeight = nextPowerOfTwo(std::max(pageHeight, size_t(1)));
      preview.atlases.push_back(LightmapPreviewAtlas{
        atlasWidth,
        atlasHeight,
        std::vector<unsigned char>(atlasWidth * atlasHeight * 3, 0)});
    }

    blitLightmap(
      preview.atlases[fullbrightPosition->page],
      std::vector<unsigned char>{255, 255, 255},
      1,
      1,
      *fullbrightPosition);
    const auto fullbrightUv = vm::vec2f{
      float(fullbrightPosition->x + AtlasPadding) + 0.5f,
      float(fullbrightPosition->y + AtlasPadding) + 0.5f,
    };

    for (size_t faceIndex = 0; faceIndex < faceLightmaps.size(); ++faceIndex)
    {
      const auto& faceLightmap = faceLightmaps[faceIndex];
      const auto& position = positions[faceIndex];

      if (position)
      {
        const auto lightmap = readLightmap(
          lighting,
          faceLightmap.lightOffset,
          faceLightmap.styles,
          faceLightmap.width * faceLightmap.height);

        blitLightmap(
          preview.atlases[position->page],
          lightmap,
          faceLightmap.width,
          faceLightmap.height,
          *position);
      }
      else if (faceLightmap.lightOffset >= 0)
      {
        // the lightmaps of this map fill the atlas, so this one is shown fullbright
        ++preview.overflowSurfaceCount;
      }

      const auto atlasIndex = position ? position->page : fullbrightPosition->page;
      const auto& atlas = preview.atlases[atlasIndex];
      const auto atlasSize = vm::vec2f{float(atlas.width), float(atlas.height)};

      const auto firstVertex = preview.vertices.size();
      for (size_t i = 0; i < faceLightmap.positions.size(); ++i)
      {
        const auto lightmapUv =
          position
            ? (faceLightmap.luxelCoords[i]
               + vm::
                 vec2f{float(position->x + AtlasPadding), float(position->y + AtlasPadding)})
                / atlasSize
            : fullbrightUv / atlasSize;

        preview.vertices.push_back(LightmapPreviewVertex{
          faceLightmap.positions[i],
          faceLightmap.normal,
          faceLightmap.uv[i],
          lightmapUv,
        });
      }

      preview.surfaces.push_back(LightmapPreviewSurface{
        faceLightmap.materialName,
        faceLightmap.entityClassname,
        atlasIndex,
        firstVertex,
        faceLightmap.positions.size(),
      });
    }

    return preview;
  }
  catch (const fs::ReaderException& e)
  {
    return Error{e.what()};
  }
}

Result<LightmapPreview> loadLightmapPreview(const std::filesystem::path& path)
{
  // the compilers write the colored lighting of a map of Quake into a file next to it;
  // the preview goes without it when it cannot be read
  const auto litPath = std::filesystem::path{path}.replace_extension(".lit");
  const auto litFile =
    fs::Disk::pathInfo(litPath) == fs::PathInfo::File
      ? fs::Disk::openFile(litPath) | kdl::value_or(std::shared_ptr<fs::CFile>{})
      : std::shared_ptr<fs::CFile>{};

  return fs::Disk::openFile(path) | kdl::and_then([&](const auto& file) {
           return loadLightmapPreview(
             file->reader(),
             litFile ? std::optional<fs::Reader>{litFile->reader()}
                     : std::optional<fs::Reader>{});
         });
}

} // namespace tb::mdl
