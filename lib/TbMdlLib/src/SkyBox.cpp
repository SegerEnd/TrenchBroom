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

#include "mdl/SkyBox.h"

#include "fs/File.h"
#include "fs/FileSystem.h"
#include "fs/PathInfo.h"
#include "gl/CubeTexture.h"
#include "gl/Texture.h"
#include "gl/TextureBuffer.h"
#include "mdl/Entity.h"
#include "mdl/EntityNodeBase.h"
#include "mdl/LoadImageTexture.h"
#include "mdl/Map.h"
#include "mdl/WorldNode.h"

#include "kd/result.h"
#include "kd/result_fold.h"
#include "kd/string_compare.h"
#include "kd/string_format.h"

#include <array>
#include <cstring>
#include <filesystem>
#include <ranges>
#include <string_view>
#include <utility>

namespace tb::mdl
{
namespace
{

/** How the image of a side of the sky must be turned for the cube map. */
struct SkySide
{
  std::string_view suffix;
  bool swapAxes;
  bool flipX;
  bool flipY;
};

/**
 * The sides of the sky, in the order in which OpenGL expects the sides of a cube map: +x,
 * -x, +y, -y, +z, -z. The engines store the images in the orientation in which they draw
 * them on the inside of a box, so they must be turned to line up with the cube map.
 */
constexpr auto SkySides = std::array<SkySide, gl::CubeSideCount>{{
  {"rt", true, false, false},
  {"lf", true, true, true},
  {"bk", false, false, true},
  {"ft", false, true, false},
  {"up", true, false, false},
  {"dn", true, false, false},
}};

/** The directories and file types which the engines look in for the sides of the sky. */
constexpr auto SkyDirectories = std::array<std::string_view, 2>{"env", "gfx/env"};
constexpr auto SkyExtensions =
  std::array<std::string_view, 5>{".tga", ".png", ".pcx", ".jpg", ".bmp"};

gl::TextureBuffer turnImage(
  const gl::TextureBuffer& buffer,
  const size_t size,
  const size_t bytesPerPixel,
  const SkySide& side)
{
  auto result = gl::TextureBuffer{size * size * bytesPerPixel};
  for (size_t y = 0; y < size; ++y)
  {
    for (size_t x = 0; x < size; ++x)
    {
      const auto sourceX = side.swapAxes ? y : x;
      const auto sourceY = side.swapAxes ? x : y;
      const auto source = (side.flipY ? size - 1 - sourceY : sourceY) * size
                          + (side.flipX ? size - 1 - sourceX : sourceX);
      std::memcpy(
        result.data() + (y * size + x) * bytesPerPixel,
        buffer.data() + source * bytesPerPixel,
        bytesPerPixel);
    }
  }
  return result;
}

Result<gl::Texture> loadSkySide(
  const fs::FileSystem& fs, const std::string& skyName, const std::string_view suffix)
{
  for (const auto& directory : SkyDirectories)
  {
    for (const auto& extension : SkyExtensions)
    {
      const auto path = std::filesystem::path{std::string{directory}}
                        / (skyName + std::string{suffix} + std::string{extension});

      if (fs.pathInfo(path) == fs::PathInfo::File)
      {
        auto result = fs.openFile(path) | kdl::and_then([](const auto& file) {
                        auto reader = file->reader();
                        return loadImageTexture(reader);
                      });
        if (result.is_success())
        {
          return result;
        }
      }
    }
  }

  return Error{fmt::format("Couldn't find the {} side of sky '{}'", suffix, skyName)};
}

} // namespace

std::string skyName(const Map& map)
{
  const auto& entity = map.worldNode().entity();
  for (const auto* key : {"sky", "skyname", "_sky"})
  {
    if (const auto* value = entity.property(key))
    {
      if (!value->empty())
      {
        return *value;
      }
    }
  }
  return "";
}

Result<std::unique_ptr<gl::CubeTexture>> loadSkyBox(
  const fs::FileSystem& fs, const std::string& skyName)
{
  if (skyName.empty())
  {
    return Error{"The map has no sky"};
  }

  return SkySides | std::views::transform([&](const auto& side) {
           return loadSkySide(fs, skyName, side.suffix);
         })
         | kdl::fold
         | kdl::and_then(
           [&](const auto& textures) -> Result<std::unique_ptr<gl::CubeTexture>> {
             const auto size = textures.front().width();
             const auto format = textures.front().format();

             auto buffers = std::array<gl::TextureBuffer, gl::CubeSideCount>{};
             for (size_t i = 0; i < gl::CubeSideCount; ++i)
             {
               const auto& texture = textures[i];
               const auto& textureBuffers = texture.buffersIfLoaded();
               if (
                 texture.width() != size || texture.height() != size
                 || texture.format() != format || textureBuffers.empty())
               {
                 return Error{fmt::format(
                   "The sides of sky '{}' must be square and have the same size and "
                   "format",
                   skyName)};
               }
               buffers[i] = turnImage(
                 textureBuffers.front(),
                 size,
                 gl::bytesPerPixelForFormat(format),
                 SkySides[i]);
             }

             return std::make_unique<gl::CubeTexture>(size, format, std::move(buffers));
           });
}

bool isSkyMaterial(const std::string& materialName)
{
  // the games name the sky texture "sky" and something, and might put it in a directory
  return kdl::ci::str_is_prefix(
    materialName.substr(materialName.find_last_of("/\\") + 1), "sky");
}

} // namespace tb::mdl
