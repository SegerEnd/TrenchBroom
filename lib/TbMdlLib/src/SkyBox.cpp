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
#include "mdl/LoadFreeImageTexture.h"
#include "mdl/Map.h"
#include "mdl/WorldNode.h"

#include "kd/result.h"
#include "kd/string_compare.h"
#include "kd/string_format.h"

#include <array>
#include <cstring>
#include <filesystem>
#include <vector>

namespace tb::mdl
{
namespace
{

/**
 * How an image must be turned to end up in the orientation which OpenGL expects for its
 * side of the cube map.
 */
enum class Rotation
{
  None,
  Clockwise,
  CounterClockwise,
  Half,
};

struct SkySide
{
  std::string_view suffix;
  Rotation rotation;
  bool mirrorHorizontally;
  bool mirrorVertically;
};

/**
 * The sides of the sky, in the order in which OpenGL expects the sides of a cube map.
 *
 * The engines name the sides after the directions of the Quake coordinate system: rt is
 * +x, lf is -x, bk is +y, ft is -y, up is +z and dn is -z. The names are not consistent
 * with each other by a quarter turn, and the images are stored in the orientation in
 * which the engines draw them on the inside of a box, so each of them has to be turned to
 * line up with the side of the cube map. These are the same turns that the lightpreview
 * tool of ericw-tools applies.
 */
constexpr auto SkySides = std::array<SkySide, gl::CubeSideCount>{{
  {"rt", Rotation::Clockwise, true, false},        // +x
  {"lf", Rotation::CounterClockwise, true, false}, // -x
  {"bk", Rotation::Half, true, false},             // +y
  {"ft", Rotation::None, true, false},             // -y
  {"up", Rotation::CounterClockwise, false, true}, // +z
  {"dn", Rotation::Clockwise, true, false},        // -z
}};

/** The directories and file types which the engines look in for the sides of the sky. */
constexpr auto SkyDirectories = std::array<std::string_view, 2>{"env", "gfx/env"};
constexpr auto SkyExtensions =
  std::array<std::string_view, 5>{".tga", ".png", ".pcx", ".jpg", ".bmp"};

/**
 * Turns and mirrors a square image. The rotation is applied first, like the image
 * libraries of the tools which define these orientations do it.
 */
gl::TextureBuffer transformImage(
  const gl::TextureBuffer& buffer,
  const size_t size,
  const size_t bytesPerPixel,
  const SkySide& side)
{
  auto result = gl::TextureBuffer{size * size * bytesPerPixel};

  const auto* source = buffer.data();
  auto* target = result.data();

  for (size_t y = 0; y < size; ++y)
  {
    for (size_t x = 0; x < size; ++x)
    {
      auto sourceX = x;
      auto sourceY = y;

      switch (side.rotation)
      {
      case Rotation::Clockwise:
        sourceX = y;
        sourceY = size - 1 - x;
        break;
      case Rotation::CounterClockwise:
        sourceX = size - 1 - y;
        sourceY = x;
        break;
      case Rotation::Half:
        sourceX = size - 1 - x;
        sourceY = size - 1 - y;
        break;
      case Rotation::None:
        break;
      }

      if (side.mirrorHorizontally)
      {
        sourceX = size - 1 - sourceX;
      }
      if (side.mirrorVertically)
      {
        sourceY = size - 1 - sourceY;
      }

      std::memcpy(
        target + (y * size + x) * bytesPerPixel,
        source + (sourceY * size + sourceX) * bytesPerPixel,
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
                        return loadFreeImageTexture(reader);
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

  auto buffers = std::array<gl::TextureBuffer, gl::CubeSideCount>{};
  auto size = size_t(0);
  auto format = GLenum(GL_RGBA);

  for (size_t i = 0; i < gl::CubeSideCount; ++i)
  {
    const auto& side = SkySides[i];

    auto texture = loadSkySide(fs, skyName, side.suffix);
    if (texture.is_error())
    {
      return std::move(texture)
             | kdl::transform([](auto) { return std::unique_ptr<gl::CubeTexture>{}; });
    }

    const auto& value = texture.value();
    if (value.width() != value.height())
    {
      return Error{
        fmt::format("The {} side of sky '{}' is not square", side.suffix, skyName)};
    }

    if (i == 0)
    {
      size = value.width();
      format = value.format();
    }
    else if (value.width() != size || value.format() != format)
    {
      return Error{fmt::format(
        "The sides of sky '{}' don't all have the same size and format", skyName)};
    }

    const auto& sideBuffers = value.buffersIfLoaded();
    if (sideBuffers.empty())
    {
      return Error{
        fmt::format("Couldn't read the {} side of sky '{}'", side.suffix, skyName)};
    }

    buffers[i] =
      transformImage(sideBuffers.front(), size, gl::bytesPerPixelForFormat(format), side);
  }

  return std::make_unique<gl::CubeTexture>(size, format, std::move(buffers));
}

bool isSkyMaterial(const std::string& materialName)
{
  // the games either name the sky texture "sky" and something, or put it in a directory
  const auto lastSeparator = materialName.find_last_of("/\\");
  const auto name = lastSeparator == std::string::npos
                      ? materialName
                      : materialName.substr(lastSeparator + 1);

  return kdl::ci::str_is_prefix(name, "sky");
}

} // namespace tb::mdl
