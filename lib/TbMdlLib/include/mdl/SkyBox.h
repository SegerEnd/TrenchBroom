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

#include <memory>
#include <string>

namespace tb::fs
{
class FileSystem;
} // namespace tb::fs

namespace tb::gl
{
class CubeTexture;
} // namespace tb::gl

namespace tb::mdl
{
class Map;

/**
 * The name of the sky of the given map, from the "sky" property of worldspawn, or from
 * "skyname" for the games which use that name instead. Empty if the map has no sky.
 */
std::string skyName(const Map& map);

/**
 * Loads the six sides of the sky with the given name into a cube map.
 *
 * The images are looked up the way the engines do it, as "env/&lt;name&gt;&lt;side&gt;"
 * for Quake 2, or as "gfx/env/&lt;name&gt;&lt;side&gt;" for Quake and Half-Life, where
 * the sides are named rt, bk, lf, ft, up and dn. They are rotated and mirrored into the
 * orientation which OpenGL expects, so that the cube map can be sampled with a direction
 * in world space.
 *
 * Returns an error if a side is missing, or if the sides are not square and of equal
 * size.
 */
Result<std::unique_ptr<gl::CubeTexture>> loadSkyBox(
  const fs::FileSystem& fs, const std::string& skyName);

/**
 * Indicates whether faces with the given material name show the sky.
 */
bool isSkyMaterial(const std::string& materialName);

} // namespace tb::mdl
