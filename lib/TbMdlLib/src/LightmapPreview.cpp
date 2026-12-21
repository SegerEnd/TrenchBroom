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

#include "base/ParserException.h"
#include "fs/DiskIO.h"
#include "fs/File.h"
#include "fs/PathInfo.h"
#include "fs/Reader.h"
#include "fs/ReaderException.h"
#include "mdl/StandardMapParser.h"

#include "kd/path_utils.h"
#include "kd/result.h"
#include "kd/string_utils.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace tb::mdl
{
namespace
{

/** Where a BSP file keeps the parts of itself which the lighting preview reads. */
struct BspLayout
{
  size_t headerSize;
  size_t lumpCount;
  size_t planesLump;
  size_t verticesLump;
  size_t texInfoLump;
  size_t facesLump;
  size_t lightingLump;
  size_t edgesLump;
  size_t surfEdgesLump;
  size_t modelsLump;
  /** The lump holding the names of the materials, if the texinfos don't carry them. */
  std::optional<size_t> materialsLump;
  size_t texInfoSize;
  size_t modelSize;
  /** Whether the lighting lump holds three bytes per luxel rather than one. */
  bool rgbLighting;
  /** Whether the faces and edges index the other lumps with 32 bits rather than 16. */
  bool wideIndices = false;
};

constexpr auto QuakeLayout = BspLayout{
  .headerSize = 4,
  .lumpCount = 15,
  .planesLump = 1,
  .verticesLump = 3,
  .texInfoLump = 6,
  .facesLump = 7,
  .lightingLump = 8,
  .edgesLump = 12,
  .surfEdgesLump = 13,
  .modelsLump = 14,
  .materialsLump = 2,
  .texInfoSize = 40,
  .modelSize = 64,
  .rgbLighting = false,
};

constexpr auto Quake2Layout = BspLayout{
  .headerSize = 8,
  .lumpCount = 19,
  .planesLump = 1,
  .verticesLump = 2,
  .texInfoLump = 5,
  .facesLump = 6,
  .lightingLump = 7,
  .edgesLump = 11,
  .surfEdgesLump = 12,
  .modelsLump = 13,
  .materialsLump = std::nullopt,
  .texInfoSize = 76,
  .modelSize = 48,
  .rgbLighting = true,
};

constexpr size_t EntitiesLump = 0;

/** World units per luxel, unless the compiler was asked for another scale. */
constexpr auto DefaultLuxelSize = 16.0f;

constexpr size_t AtlasSize = 2048;
/** As many pages as the largest maps need, and few enough to bound the memory used. */
constexpr size_t MaxAtlasPages = 16;
/** Padding around each lightmap in the atlas, to keep neighbors from bleeding in. */
constexpr size_t AtlasPadding = 1;

/** The styles of the lights which reach a face, each of which has its own lightmap. */
using LightStyles = std::array<unsigned char, 4>;
constexpr unsigned char NoStyle = 255;
constexpr auto NoStyles = LightStyles{NoStyle, NoStyle, NoStyle, NoStyle};

/** Maps positions to material or lightmap coordinates. */
struct Projection
{
  vm::vec3f uAxis;
  float uOffset;
  vm::vec3f vAxis;
  float vOffset;

  vm::vec2f operator()(const vm::vec3f& position) const
  {
    return {vm::dot(position, uAxis) + uOffset, vm::dot(position, vAxis) + vOffset};
  }
};

struct TexInfo
{
  Projection projection;
  std::string materialName;
  /** Whether the engine doesn't draw the faces. */
  bool noDraw;
};

/** A lightmap whose projection is independent of the material of its face. */
struct DecoupledLightmap
{
  size_t width;
  size_t height;
  Projection projection;
};

struct Face
{
  size_t planeIndex;
  bool flipped;
  size_t firstSurfEdge;
  size_t surfEdgeCount;
  size_t texInfoIndex;
  LightStyles styles;
  /** The index of the first byte of light of this face, or nullopt if it is unlit. */
  std::optional<size_t> lightOffset;
  float luxelSize = DefaultLuxelSize;
  std::optional<DecoupledLightmap> decoupledLightmap;
  std::string entityClassname;
};

/** The parts of a compiled map which the lighting preview is made of. */
struct Bsp
{
  std::vector<vm::vec3f> planeNormals;
  std::vector<vm::vec3f> vertices;
  std::vector<std::array<size_t, 2>> edges;
  std::vector<int> surfEdges;
  std::vector<TexInfo> texInfos;
  std::vector<Face> faces;
  /** Three bytes per luxel. */
  std::vector<unsigned char> lighting;
};

/** A face of a compiled map along with its lightmap, whose size is 0 if it is unlit. */
struct LitFace
{
  const Face* face;
  std::vector<LightmapPreviewVertex> vertices;
  size_t width = 0;
  size_t height = 0;
};

/**
 * Finds the layout of a compiled map from its header, or nullopt if the format is not
 * supported.
 *
 * Quake maps begin with their version number, 29, or 30 for the variant of Half-Life,
 * which bakes its light in color. Quake 2 maps begin with a magic string and the version
 * number 38. BSP2 and 2PSB extend the format of Quake with wide indices, and QBSP extends
 * that of Quake 2.
 */
std::optional<BspLayout> readLayout(fs::Reader reader)
{
  const auto variant = [](auto layout, const bool rgbLighting, const bool wideIndices) {
    layout.rgbLighting = rgbLighting;
    layout.wideIndices = wideIndices;
    return layout;
  };

  if (!reader.canRead(Quake2Layout.headerSize))
  {
    return std::nullopt;
  }

  const auto magic = reader.readString(4);
  if (magic == "IBSP" || magic == "QBSP")
  {
    return reader.readInt<int32_t>() == 38
             ? std::optional{variant(Quake2Layout, true, magic == "QBSP")}
             : std::nullopt;
  }
  if (magic == "BSP2" || magic == "2PSB")
  {
    return variant(QuakeLayout, false, true);
  }

  reader.seekFromBegin(0);
  const auto version = reader.readInt<int32_t>();
  return version == 29 || version == 30
           ? std::optional{variant(QuakeLayout, version == 30, false)}
           : std::nullopt;
}

/** Reads as many records of the given size as the reader holds. */
template <typename F>
auto readRecords(fs::Reader reader, const size_t recordSize, const F& readRecord)
{
  auto result = std::vector<std::invoke_result_t<F, fs::Reader&>>{};
  result.reserve(reader.size() / recordSize);
  for (size_t i = 0; i < reader.size() / recordSize; ++i)
  {
    reader.seekFromBegin(i * recordSize);
    result.push_back(readRecord(reader));
  }
  return result;
}

std::vector<unsigned char> readBytes(fs::Reader reader)
{
  auto result = std::vector<unsigned char>(reader.size());
  reader.read(result.data(), result.size());
  return result;
}

vm::vec3f readVec3(fs::Reader& reader)
{
  return reader.readVec<float, 3>();
}

Projection readProjection(fs::Reader& reader)
{
  // braced initializers are evaluated in order
  return Projection{
    readVec3(reader),
    reader.readFloat<float>(),
    readVec3(reader),
    reader.readFloat<float>()};
}

/**
 * Reads a compiled map of any supported format.
 */
class BspReader
{
private:
  fs::Reader m_reader;
  BspLayout m_layout;
  std::vector<fs::Reader> m_lumps;
  /** The lumps of the BSPX directory, which the light compilers put their own data in. */
  std::map<std::string, fs::Reader> m_bspxLumps;

public:
  BspReader(fs::Reader reader, const BspLayout& layout)
    : m_reader{std::move(reader)}
    , m_layout{layout}
  {
    readDirectories();
  }

  Bsp read(const std::optional<fs::Reader>& litReader) const
  {
    return Bsp{
      readRecords(m_lumps[m_layout.planesLump], 20, readVec3),
      readRecords(m_lumps[m_layout.verticesLump], 12, readVec3),
      readRecords(
        m_lumps[m_layout.edgesLump],
        m_layout.wideIndices ? 8 : 4,
        [&](auto& reader) { return std::array{readIndex(reader), readIndex(reader)}; }),
      readRecords(
        m_lumps[m_layout.surfEdgesLump],
        4,
        [](auto& reader) { return reader.template readInt<int32_t>(); }),
      readTexInfos(),
      readFaces(),
      readLighting(litReader),
    };
  }

private:
  void readDirectories()
  {
    const auto readEntry = [&](auto& reader) {
      const auto offset = reader.template readInt<int32_t>();
      const auto length = reader.template readInt<int32_t>();
      if (offset < 0 || length < 0 || size_t(offset) + size_t(length) > m_reader.size())
      {
        throw fs::ReaderException{"BSP file is damaged: a lump exceeds the file"};
      }
      return std::pair{size_t(offset), size_t(length)};
    };

    auto reader = m_reader;
    reader.seekFromBegin(m_layout.headerSize);

    auto lumpsEnd = m_layout.headerSize;
    for (size_t i = 0; i < m_layout.lumpCount; ++i)
    {
      const auto [offset, length] = readEntry(reader);
      m_lumps.push_back(m_reader.subReaderFromBegin(offset, length));
      lumpsEnd = std::max(lumpsEnd, offset + length);
    }

    // the BSPX directory follows the regular lumps, aligned to four bytes
    const auto bspxOffset = (lumpsEnd + 3) & ~size_t(3);
    if (bspxOffset + 8 > m_reader.size())
    {
      return;
    }

    reader.seekFromBegin(bspxOffset);
    if (reader.readString(4) == "BSPX")
    {
      const auto lumpCount = reader.readSize<uint32_t>();
      for (size_t i = 0; i < lumpCount; ++i)
      {
        const auto name = reader.readString(24);
        const auto [offset, length] = readEntry(reader);
        m_bspxLumps.emplace(name, m_reader.subReaderFromBegin(offset, length));
      }
    }
  }

  std::optional<fs::Reader> bspxLump(const std::string& name) const
  {
    const auto it = m_bspxLumps.find(name);
    return it != m_bspxLumps.end() ? std::optional{it->second} : std::nullopt;
  }

  size_t readIndex(fs::Reader& reader) const
  {
    return m_layout.wideIndices ? reader.readSize<uint32_t>()
                                : reader.readSize<uint16_t>();
  }

  /** Grey light is expanded to three bytes per luxel, so its offsets grow with it. */
  std::optional<size_t> readLightOffset(fs::Reader& reader) const
  {
    const auto offset = reader.readInt<int32_t>();
    return offset >= 0 ? std::optional{size_t(offset) * (m_layout.rgbLighting ? 1 : 3)}
                       : std::nullopt;
  }

  /** The names in the miptex directory, which Quake's texinfos refer to by index. */
  std::vector<std::string> readMaterialNames() const
  {
    auto reader = m_lumps[*m_layout.materialsLump];
    if (!reader.canRead(sizeof(uint32_t)))
    {
      return {};
    }

    const auto count = reader.readSize<uint32_t>();
    return readRecords(
      reader.subReaderFromCurrent(
        std::min(count * sizeof(int32_t), reader.size() - reader.position())),
      sizeof(int32_t),
      [&](auto& offsetReader) {
        // the compilers leave out the materials which they could not find
        const auto offset = offsetReader.template readInt<int32_t>();
        return offset >= 0 && size_t(offset) + 16 <= reader.size()
                 ? reader.subReaderFromBegin(size_t(offset), 16).readString(16)
                 : std::string{};
      });
  }

  std::vector<TexInfo> readTexInfos() const
  {
    const auto& lump = m_lumps[m_layout.texInfoLump];
    if (!m_layout.materialsLump)
    {
      return readRecords(lump, m_layout.texInfoSize, [](auto& reader) {
        const auto projection = readProjection(reader);
        const auto noDraw = (reader.template readInt<int32_t>() & 0x80) != 0;
        reader.seekForward(sizeof(int32_t)); // value
        return TexInfo{projection, reader.readString(32), noDraw};
      });
    }

    const auto materialNames = readMaterialNames();
    return readRecords(lump, m_layout.texInfoSize, [&](auto& reader) {
      const auto projection = readProjection(reader);
      const auto materialIndex = reader.template readSize<int32_t>();
      return TexInfo{
        projection,
        materialIndex < materialNames.size() ? materialNames[materialIndex] : "",
        false};
    });
  }

  std::vector<Face> readFaces() const
  {
    auto faces = readRecords(
      m_lumps[m_layout.facesLump], m_layout.wideIndices ? 28 : 20, [&](auto& reader) {
        auto face = Face{};
        face.planeIndex = readIndex(reader);
        face.flipped = readIndex(reader) != 0;
        face.firstSurfEdge = reader.template readSize<int32_t>();
        face.surfEdgeCount = readIndex(reader);
        face.texInfoIndex = readIndex(reader);
        reader.read(face.styles.data(), face.styles.size());
        face.lightOffset = readLightOffset(reader);
        return face;
      });

    readEntityClassnames(faces);
    if (const auto lump = bspxLump("DECOUPLED_LM"))
    {
      readDecoupledLightmaps(*lump, faces);
    }
    else
    {
      readLightmapScales(faces);
    }
    return faces;
  }

  /**
   * Finds the entities which the faces belong to. The "model" property of a brush entity
   * names its model, which ends with the range of faces it is made of.
   */
  void readEntityClassnames(std::vector<Face>& faces) const
  {
    const auto models =
      readRecords(m_lumps[m_layout.modelsLump], m_layout.modelSize, [&](auto& reader) {
        reader.seekForward(m_layout.modelSize - 2 * sizeof(int32_t));
        return std::array{
          reader.template readSize<int32_t>(), reader.template readSize<int32_t>()};
      });

    auto entitiesReader = m_lumps[EntitiesLump];
    const auto entities = entitiesReader.readString(entitiesReader.size());

    try
    {
      auto properties = std::map<std::string, std::string>{};
      auto tokenizer = QuakeMapTokenizer{entities};
      for (auto token = tokenizer.nextToken(); !token.hasType(QuakeMapToken::Eof);
           token = tokenizer.nextToken())
      {
        if (token.hasType(QuakeMapToken::String))
        {
          properties[token.data()] = tokenizer.nextToken().data();
        }
        else if (token.hasType(QuakeMapToken::CBrace))
        {
          const auto& model = properties["model"];
          const auto modelIndex =
            model.starts_with('*') ? kdl::str_to_size(model.substr(1)) : std::nullopt;
          if (modelIndex && *modelIndex < models.size())
          {
            const auto [firstFace, faceCount] = models[*modelIndex];
            for (auto i = firstFace; i < faces.size() && i - firstFace < faceCount; ++i)
            {
              faces[i].entityClassname = properties["classname"];
            }
          }
          properties.clear();
        }
      }
    }
    catch (const ParserException&)
    {
      // the classnames only decide which faces are see-through, so do without the rest
    }
  }

  /** Reads the lightmaps which are independent of the materials of their faces. */
  void readDecoupledLightmaps(fs::Reader reader, std::vector<Face>& faces) const
  {
    for (auto& face : faces | std::views::take(reader.size() / 40))
    {
      const auto width = reader.readSize<uint16_t>();
      const auto height = reader.readSize<uint16_t>();
      const auto lightOffset = readLightOffset(reader);
      face.lightOffset = width > 0 && height > 0 ? lightOffset : std::nullopt;
      face.decoupledLightmap = DecoupledLightmap{width, height, readProjection(reader)};
    }
  }

  /**
   * Reads the lightmaps which were baked at a scale of their own. This is the older way
   * of doing so, which DECOUPLED_LM replaces. The offsets and styles are left out if they
   * are the same as those of the faces.
   */
  void readLightmapScales(std::vector<Face>& faces) const
  {
    // sixteen bit styles describe lightmaps which are not read here
    auto shifts = bspxLump("LMSHIFT");
    if (!shifts || shifts->size() < faces.size() || bspxLump("LMSTYLE16"))
    {
      return;
    }

    for (auto& face : faces)
    {
      // bounded because a larger scale makes no sense, and overflows eventually
      const auto shift = std::min(shifts->readInt<uint8_t>(), 16);
      face.luxelSize = float(1 << shift);
    }

    if (auto offsets = bspxLump("LMOFFSET");
        offsets && offsets->size() >= faces.size() * 4)
    {
      for (auto& face : faces)
      {
        face.lightOffset = readLightOffset(*offsets);
      }
    }

    if (auto styles = bspxLump("LMSTYLE"); styles && styles->size() >= faces.size())
    {
      // the lump can hold more styles per face than a face can, which are left out
      const auto stylesPerFace = faces.empty() ? 0 : styles->size() / faces.size();
      for (size_t i = 0; i < faces.size(); ++i)
      {
        styles->seekFromBegin(i * stylesPerFace);
        faces[i].styles = NoStyles;
        styles->read(
          faces[i].styles.data(), std::min(stylesPerFace, faces[i].styles.size()));
      }
    }
  }

  /**
   * Reads the light which the compiler baked. Quake bakes it in shades of grey, but the
   * compilers can put its colors into a ".lit" file next to the map, or into a lump of
   * their own, with three bytes for every shade of grey.
   */
  std::vector<unsigned char> readLighting(std::optional<fs::Reader> litReader) const
  {
    auto lighting = readBytes(m_lumps[m_layout.lightingLump]);
    if (m_layout.rgbLighting)
    {
      return lighting;
    }

    const auto rgbLump = bspxLump("RGBLIGHTING");
    const auto rgbSize =
      !lighting.empty() ? lighting.size() * 3 : (rgbLump ? rgbLump->size() : 0);

    if (
      litReader && litReader->canRead(8 + rgbSize) && litReader->readString(4) == "QLIT"
      && litReader->readInt<int32_t>() == 1)
    {
      return readBytes(litReader->subReaderFromCurrent(rgbSize));
    }
    if (rgbLump && rgbLump->size() >= rgbSize)
    {
      return readBytes(rgbLump->subReaderFromBegin(0, rgbSize));
    }

    auto result = std::vector<unsigned char>{};
    result.reserve(rgbSize);
    for (const auto grey : lighting)
    {
      result.insert(result.end(), 3, grey);
    }
    return result;
  }
};

/**
 * Projects a face onto its lightmap. The lightmap UV coordinates of the vertices are in
 * luxels until the lightmap has been packed.
 *
 * Returns nullopt if the engine doesn't draw the face or if the file is damaged.
 */
std::optional<LitFace> projectFace(const Bsp& bsp, const Face& face)
{
  if (
    face.surfEdgeCount < 3 || face.texInfoIndex >= bsp.texInfos.size()
    || bsp.texInfos[face.texInfoIndex].noDraw
    || face.planeIndex >= bsp.planeNormals.size()
    || face.surfEdgeCount > bsp.surfEdges.size()
    || face.firstSurfEdge > bsp.surfEdges.size() - face.surfEdgeCount)
  {
    return std::nullopt;
  }

  auto result = LitFace{};
  result.face = &face;

  const auto& texInfo = bsp.texInfos[face.texInfoIndex];
  const auto& planeNormal = bsp.planeNormals[face.planeIndex];
  for (size_t i = 0; i < face.surfEdgeCount; ++i)
  {
    const auto surfEdge = bsp.surfEdges[face.firstSurfEdge + i];
    const auto edgeIndex = size_t(std::abs(int64_t(surfEdge)));
    const auto vertexIndex = edgeIndex < bsp.edges.size()
                               ? bsp.edges[edgeIndex][size_t(surfEdge < 0)]
                               : bsp.vertices.size();
    if (vertexIndex >= bsp.vertices.size())
    {
      return std::nullopt;
    }

    const auto& position = bsp.vertices[vertexIndex];
    result.vertices.push_back(LightmapPreviewVertex{
      position,
      face.flipped ? -planeNormal : planeNormal,
      texInfo.projection(position),
      vm::vec2f{0, 0}});
  }

  if (!face.lightOffset)
  {
    return result;
  }

  if (const auto& decoupledLightmap = face.decoupledLightmap)
  {
    result.width = decoupledLightmap->width;
    result.height = decoupledLightmap->height;
    for (auto& vertex : result.vertices)
    {
      // the compilers store the offsets shifted by half a luxel
      vertex.lightmapUv =
        decoupledLightmap->projection(vertex.position) + vm::vec2f{0.5f, 0.5f};
    }
    return result;
  }

  // the luxels are spaced evenly along the material projection
  auto min = result.vertices.front().uv;
  auto max = min;
  for (const auto& vertex : result.vertices)
  {
    min = vm::min(min, vertex.uv);
    max = vm::max(max, vertex.uv);
  }
  min = vm::floor(min / face.luxelSize);
  max = vm::ceil(max / face.luxelSize);

  for (auto& vertex : result.vertices)
  {
    vertex.lightmapUv = vertex.uv / face.luxelSize - min + vm::vec2f{0.5f, 0.5f};
  }

  // fmin maps the sizes which don't fit an integer, or aren't numbers, to one too large
  const auto size = max - min + vm::vec2f{1, 1};
  result.width = size_t(std::fmin(size.x(), float(AtlasSize + 1)));
  result.height = size_t(std::fmin(size.y(), float(AtlasSize + 1)));
  return result;
}

/**
 * Adds up the lightmaps of all styles of a face, which previews the map with all of its
 * switchable and animated lights turned on.
 */
std::vector<unsigned char> readLightmap(
  const std::vector<unsigned char>& lighting, const Face& face, const size_t luxelCount)
{
  auto result = std::vector<unsigned char>(luxelCount * 3, 0);
  auto offset = *face.lightOffset;
  for (const auto style : face.styles)
  {
    if (style == NoStyle || offset + result.size() > lighting.size())
    {
      break;
    }

    for (auto& value : result)
    {
      value = static_cast<unsigned char>(std::min(255, value + lighting[offset++]));
    }
  }
  return result;
}

/**
 * Packs lightmaps into rows from the top of a page to its bottom, and begins another page
 * when the last one is full. Wastes the least space if the tallest lightmaps come first.
 */
class LightmapPacker
{
private:
  std::vector<LightmapPreviewAtlas>& m_pages;
  size_t m_x = 0;
  size_t m_y = AtlasSize;

public:
  explicit LightmapPacker(std::vector<LightmapPreviewAtlas>& pages)
    : m_pages{pages}
  {
  }

  /**
   * Reserves space on the last page, and returns the position of its first luxel, or
   * nullopt if the lightmap is too large or if there are too many of them.
   */
  std::optional<vm::vec<size_t, 2>> insert(const size_t width, const size_t height)
  {
    const auto paddedWidth = width + 2 * AtlasPadding;
    const auto paddedHeight = height + 2 * AtlasPadding;
    if (paddedWidth > AtlasSize || paddedHeight > AtlasSize)
    {
      return std::nullopt;
    }

    if (m_x + paddedWidth > AtlasSize)
    {
      m_x = 0;
      m_y = m_pages.back().height;
    }
    if (m_y + paddedHeight > AtlasSize)
    {
      if (m_pages.size() == MaxAtlasPages)
      {
        return std::nullopt;
      }
      m_pages.push_back(LightmapPreviewAtlas{AtlasSize, 0, {}});
      m_x = 0;
      m_y = 0;
    }

    auto& page = m_pages.back();
    page.height = std::max(page.height, m_y + paddedHeight);
    page.rgb.resize(page.width * page.height * 3);

    const auto x = std::exchange(m_x, m_x + paddedWidth);
    return vm::vec<size_t, 2>{x + AtlasPadding, m_y + AtlasPadding};
  }
};

/** Copies a lightmap into the atlas, extending its border into the padding. */
void copyLightmap(
  LightmapPreviewAtlas& page,
  const vm::vec<size_t, 2>& position,
  const std::vector<unsigned char>& lightmap,
  const size_t width,
  const size_t height)
{
  for (size_t y = 0; y < height + 2 * AtlasPadding; ++y)
  {
    const auto sourceY = std::clamp(y, AtlasPadding, height) - AtlasPadding;
    for (size_t x = 0; x < width + 2 * AtlasPadding; ++x)
    {
      const auto sourceX = std::clamp(x, AtlasPadding, width) - AtlasPadding;
      const auto targetX = position.x() - AtlasPadding + x;
      const auto targetY = position.y() - AtlasPadding + y;
      std::copy_n(
        &lightmap[(sourceY * width + sourceX) * 3],
        3,
        &page.rgb[(targetY * page.width + targetX) * 3]);
    }
  }
}

LightmapPreview buildPreview(const Bsp& bsp, std::vector<LitFace> litFaces)
{
  auto result = LightmapPreview{};
  auto packer = LightmapPacker{result.atlases};

  // unlit faces share a white luxel, which is packed first and so always fits
  const auto fullbright = *packer.insert(1, 1);
  copyLightmap(result.atlases.front(), fullbright, {255, 255, 255}, 1, 1);

  std::ranges::stable_sort(litFaces, std::greater{}, &LitFace::height);
  for (auto& [face, vertices, width, height] : litFaces)
  {
    const auto position = face->lightOffset ? packer.insert(width, height) : std::nullopt;
    if (position)
    {
      copyLightmap(
        result.atlases.back(),
        *position,
        readLightmap(bsp.lighting, *face, width * height),
        width,
        height);
    }
    else if (face->lightOffset)
    {
      ++result.overflowSurfaceCount;
    }

    result.surfaces.push_back(LightmapPreviewSurface{
      bsp.texInfos[face->texInfoIndex].materialName,
      face->entityClassname,
      position ? result.atlases.size() - 1 : 0,
      result.vertices.size(),
      vertices.size()});

    for (auto& vertex : vertices)
    {
      vertex.lightmapUv = position ? vertex.lightmapUv + vm::vec2f{*position}
                                   : vm::vec2f{fullbright} + vm::vec2f{0.5f, 0.5f};
      result.vertices.push_back(vertex);
    }
  }

  // the pages have their final size only now
  for (auto& atlas : result.atlases)
  {
    atlas.height = std::bit_ceil(atlas.height);
    atlas.rgb.resize(atlas.width * atlas.height * 3);
  }
  for (const auto& surface : result.surfaces)
  {
    const auto& atlas = result.atlases[surface.atlasIndex];
    for (size_t i = 0; i < surface.vertexCount; ++i)
    {
      auto& uv = result.vertices[surface.firstVertex + i].lightmapUv;
      uv = uv / vm::vec2f{float(atlas.width), float(atlas.height)};
    }
  }

  return result;
}

} // namespace

bool canLoadLightmapPreview(const std::filesystem::path& path)
{
  return kdl::path_has_extension(kdl::path_to_lower(path), ".bsp")
         && (fs::Disk::openFile(path) | kdl::transform([](const auto& file) {
               return readLayout(file->reader()) != std::nullopt;
             })
             | kdl::value_or(false));
}

Result<LightmapPreview> loadLightmapPreview(
  fs::Reader reader, std::optional<fs::Reader> litReader)
{
  try
  {
    const auto layout = readLayout(reader);
    if (!layout)
    {
      return Error{
        "Unsupported BSP format: only the compiled maps of Quake, Half-Life, Quake 2 and "
        "qbism can be previewed"};
    }

    const auto bsp = BspReader{reader, *layout}.read(litReader);
    if (bsp.lighting.empty())
    {
      return Error{"BSP file contains no lighting data, run the light compiler first"};
    }

    auto litFaces = std::vector<LitFace>{};
    for (const auto& face : bsp.faces)
    {
      if (auto litFace = projectFace(bsp, face))
      {
        litFaces.push_back(std::move(*litFace));
      }
    }
    if (litFaces.empty())
    {
      return Error{"BSP file contains no visible faces"};
    }

    return buildPreview(bsp, std::move(litFaces));
  }
  catch (const fs::ReaderException& e)
  {
    return Error{e.what()};
  }
}

Result<LightmapPreview> loadLightmapPreview(const std::filesystem::path& path)
{
  // the preview goes without the colored lighting if it cannot be read
  const auto litPath = std::filesystem::path{path}.replace_extension(".lit");
  const auto litReader =
    fs::Disk::pathInfo(litPath) == fs::PathInfo::File
      ? fs::Disk::openFile(litPath) | kdl::transform([](const auto& file) {
          return std::optional<fs::Reader>{file->reader().buffer()};
        }) | kdl::value_or(std::nullopt)
      : std::nullopt;

  return fs::Disk::openFile(path) | kdl::and_then([&](const auto& file) {
           return loadLightmapPreview(file->reader().buffer(), litReader);
         });
}

} // namespace tb::mdl
