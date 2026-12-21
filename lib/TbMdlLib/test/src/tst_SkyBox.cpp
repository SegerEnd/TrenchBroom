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

#include "fs/File.h"
#include "fs/TestFileSystem.h"
#include "gl/CubeTexture.h"
#include "gl/TestGl.h"
#include "mdl/CatchConfig.h"
#include "mdl/SkyBox.h"

#include "kd/result.h"

#include "vm/vec.h"

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{
namespace
{

using Rgb = std::array<unsigned char, 3>;

/** A 2 by 2 image has one pixel per corner of its side, so colour the cube's corners. */
Rgb cornerColor(const vm::vec3i& corner)
{
  const auto channel = [](const int c) {
    return static_cast<unsigned char>(c > 0 ? 255 : 0);
  };
  return {channel(corner.x()), channel(corner.y()), channel(corner.z())};
}

struct SideAxes
{
  std::string suffix;
  vm::vec3i forward;
  vm::vec3i right;
  vm::vec3i down;
};

fs::Entry makeSide(const SideAxes& side)
{
  // an uncompressed 24 bit TGA of 2 by 2 pixels which starts at the top left
  auto tga =
    std::vector<unsigned char>{0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 2, 0, 24, 32};
  for (const auto y : {-1, 1})
  {
    for (const auto x : {-1, 1})
    {
      const auto [r, g, b] = cornerColor(side.forward + side.right * x + side.down * y);
      tga.insert(tga.end(), {b, g, r});
    }
  }

  auto buffer = std::make_unique<char[]>(tga.size());
  std::ranges::copy(tga, buffer.get());
  return fs::FileEntry{
    "test_" + side.suffix + ".tga",
    std::make_shared<fs::OwningBufferFile>(std::move(buffer), tga.size())};
}

struct UploadGl : gl::TestGl
{
  std::vector<std::array<Rgb, 4>> sides;

  void texImage2D(
    GLenum,
    GLint,
    GLint,
    GLsizei,
    GLsizei,
    GLint,
    const GLenum format,
    GLenum,
    const GLvoid* data) override
  {
    const auto* bytes = static_cast<const unsigned char*>(data);
    const auto bytesPerPixel = gl::bytesPerPixelForFormat(format);
    const auto red = size_t(format == GL_BGR || format == GL_BGRA ? 2 : 0);

    auto& side = sides.emplace_back();
    for (size_t i = 0; i < 4; ++i)
    {
      const auto* pixel = bytes + i * bytesPerPixel;
      side[i] = {pixel[red], pixel[1], pixel[2 - red]};
    }
  }
};

} // namespace

TEST_CASE("loadSkyBox")
{
  // how the engines show the images to a player who looks at them from inside the sky;
  // the player faces rt and then looks up or down to see up and dn
  const auto images = std::vector<SideAxes>{
    {"rt", {1, 0, 0}, {0, -1, 0}, {0, 0, -1}},
    {"bk", {0, 1, 0}, {1, 0, 0}, {0, 0, -1}},
    {"lf", {-1, 0, 0}, {0, 1, 0}, {0, 0, -1}},
    {"ft", {0, -1, 0}, {-1, 0, 0}, {0, 0, -1}},
    {"up", {0, 0, 1}, {0, -1, 0}, {1, 0, 0}},
    {"dn", {0, 0, -1}, {0, -1, 0}, {-1, 0, 0}},
  };

  auto files = std::vector<fs::Entry>{};
  for (const auto& image : images)
  {
    files.push_back(makeSide(image));
  }

  SECTION("shows every image in the direction in which the engines show it")
  {
    const auto fs = fs::TestFileSystem{
      fs::DirectoryEntry{"", {fs::DirectoryEntry{"env", std::move(files)}}}, {}};

    auto gl = UploadGl{};
    const auto texture = loadSkyBox(fs, "test_") | kdl::value();
    texture->upload(gl);

    // the axes along which OpenGL looks up the sides of a cube map, see the section "Cube
    // Map Texture Selection" of its specification
    const auto cubeMap = std::vector<SideAxes>{
      {"+x", {1, 0, 0}, {0, 0, -1}, {0, -1, 0}},
      {"-x", {-1, 0, 0}, {0, 0, 1}, {0, -1, 0}},
      {"+y", {0, 1, 0}, {1, 0, 0}, {0, 0, 1}},
      {"-y", {0, -1, 0}, {1, 0, 0}, {0, 0, -1}},
      {"+z", {0, 0, 1}, {1, 0, 0}, {0, -1, 0}},
      {"-z", {0, 0, -1}, {-1, 0, 0}, {0, -1, 0}},
    };

    REQUIRE(gl.sides.size() == cubeMap.size());
    for (size_t i = 0; i < cubeMap.size(); ++i)
    {
      const auto& [name, forward, right, down] = cubeMap[i];
      CAPTURE(name);
      CHECK(
        gl.sides[i]
        == std::array{
          cornerColor(forward - right - down),
          cornerColor(forward + right - down),
          cornerColor(forward - right + down),
          cornerColor(forward + right + down)});
    }
  }

  SECTION("fails if a side is missing")
  {
    files.pop_back();
    const auto fs = fs::TestFileSystem{
      fs::DirectoryEntry{"", {fs::DirectoryEntry{"env", std::move(files)}}}, {}};

    CHECK(loadSkyBox(fs, "test_").is_error());
  }
}

TEST_CASE("isSkyMaterial")
{
  SECTION("materials which show the sky")
  {
    // Quake names its sky textures with a "sky" prefix, Half-Life names it "SKY", and
    // Quake 2 puts it in a directory of its own
    CHECK(isSkyMaterial("sky"));
    CHECK(isSkyMaterial("SKY"));
    CHECK(isSkyMaterial("sky1"));
    CHECK(isSkyMaterial("sky4"));
    CHECK(isSkyMaterial("special/sky"));
    CHECK(isSkyMaterial("e1u1/sky1"));
    CHECK(isSkyMaterial("textures\\special\\Sky"));
  }

  SECTION("materials which don't")
  {
    CHECK_FALSE(isSkyMaterial(""));
    CHECK_FALSE(isSkyMaterial("base/BRCK07"));
    CHECK_FALSE(isSkyMaterial("prototype/dev"));
    CHECK_FALSE(isSkyMaterial("special/trigger"));

    // only the last part of the path names the material
    CHECK_FALSE(isSkyMaterial("sky/wall"));
  }

  SECTION("the prefix is matched the way the engines match it")
  {
    // Quake matches any texture whose name starts with "sky", so a material named after
    // something else that happens to start the same way shows the sky there too
    CHECK(isSkyMaterial("skyscraper"));
  }
}

} // namespace tb::mdl
