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

#pragma once

#include "base/Result.h"
#include "fs/Reader.h"

#include "vm/vec.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace tb::mdl
{

/**
 * A vertex of a face of a compiled map, carrying both material and lightmap UV
 * coordinates.
 */
struct LightmapPreviewVertex
{
  vm::vec3f position;
  vm::vec3f normal;
  /** Material UV coordinates in texels, to be divided by the material texture size. */
  vm::vec2f uv;
  /** Normalized coordinates into the lightmap atlas. */
  vm::vec2f lightmapUv;
};

/**
 * A convex polygon of a compiled map. The vertices are stored in the vertex list of the
 * containing LightmapPreview and can be rendered as a polygon or triangle fan.
 */
struct LightmapPreviewSurface
{
  std::string materialName;
  /**
   * The classname of the brush entity this surface belongs to, and empty for the surfaces
   * of the world. The editor draws the brushes of some entities, e.g. triggers,
   * see-through, and it knows them by their classname.
   */
  std::string entityClassname;
  /** The page of the atlas which the lightmap UVs of the vertices address. */
  size_t atlasIndex;
  size_t firstVertex;
  size_t vertexCount;
};

/**
 * An RGB texture containing the lightmaps of some of the surfaces of a compiled map.
 */
struct LightmapPreviewAtlas
{
  size_t width = 0;
  size_t height = 0;
  std::vector<unsigned char> rgb;
};

/**
 * The lit geometry of a compiled map, used to preview the result of the light compiler in
 * the editor.
 */
struct LightmapPreview
{
  std::vector<LightmapPreviewVertex> vertices;
  std::vector<LightmapPreviewSurface> surfaces;
  /**
   * The lightmaps of the surfaces, packed into one page per texture. A map is rarely
   * large enough to need more than one.
   */
  std::vector<LightmapPreviewAtlas> atlases;
  /**
   * The number of surfaces whose lightmaps did not fit into the atlas, and which are
   * shown at full brightness instead.
   */
  size_t overflowSurfaceCount = 0;
};

/**
 * Indicates whether the given file can be loaded as a lightmap preview. Only checks the
 * file extension and the BSP header.
 */
bool canLoadLightmapPreview(const std::filesystem::path& path, fs::Reader reader);

/**
 * Indicates whether the file at the given path can be loaded as a lightmap preview.
 */
bool canLoadLightmapPreview(const std::filesystem::path& path);

/**
 * Loads the lit geometry of a compiled map from a Quake (bsp29 and its BSP2 and 2PSB
 * extensions), Half-Life (bsp30), Quake 2 (IBSP 38) or qbism (QBSP 38) BSP file.
 *
 * The lightmaps are read from the lighting lump of the file, or from its BSPX
 * DECOUPLED_LM, LMSHIFT, LMOFFSET, LMSTYLE and RGBLIGHTING lumps where those apply. The
 * Quake formats light their maps in shades of grey; their colored lighting lives in a
 * separate file, which is passed as @p litReader.
 *
 * Returns an error if the file is not a supported BSP file or if it contains no lighting
 * data.
 */
Result<LightmapPreview> loadLightmapPreview(
  fs::Reader reader, std::optional<fs::Reader> litReader = std::nullopt);

/**
 * Loads the lit geometry of the compiled map at the given path, along with the colored
 * lighting in the ".lit" file next to it, if there is one.
 */
Result<LightmapPreview> loadLightmapPreview(const std::filesystem::path& path);

} // namespace tb::mdl
