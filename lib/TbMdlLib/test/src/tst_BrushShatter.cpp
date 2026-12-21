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


#include "mdl/Brush.h"
#include "mdl/BrushBuilder.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushShatter.h"
#include "mdl/CatchConfig.h"
#include "mdl/CircleShape.h"
#include "mdl/MapFormat.h"
#include "mdl/SurfaceAttributes.h"
#include "mdl/UvAttributes.h"

#include "kd/result.h"

#include "vm/bbox.h"
#include "vm/vec.h"

#include <algorithm>
#include <numeric>
#include <optional>
#include <ranges>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

namespace tb::mdl
{
namespace
{

double volume(const Brush& brush)
{
  // the volume of the pyramids between the center and each face
  const auto center = brush.bounds().center();
  return std::accumulate(
    brush.faces().begin(),
    brush.faces().end(),
    0.0,
    [&](const auto sum, const auto& face) {
      return sum + face.area() * -face.boundary().point_distance(center) / 3.0;
    });
}

} // namespace

TEST_CASE("BrushShatter")
{
  constexpr auto Format = MapFormat::Valve;
  const auto worldBounds = vm::bbox3d{8192.0};
  const auto builder = BrushBuilder{Format, worldBounds};

  const auto cube =
    builder.createCuboid(vm::bbox3d{{-64, -64, -64}, {64, 64, 64}}, "wall")
    | kdl::value();

  const auto shatter = [&](
                         const Brush& brush,
                         const std::optional<vm::vec3d>& impact,
                         const size_t pieceCount,
                         const uint32_t seed = 0) {
    return shatterBrush(
      brush,
      Format,
      worldBounds,
      "rock",
      UvAttributes{.scale = {0.5f, 0.5f}},
      impact,
      pieceCount,
      seed);
  };

  SECTION("shatterBrush")
  {
    SECTION("Pieces fill the brush exactly")
    {
      const auto brush = GENERATE_COPY(
        cube,
        builder.createCuboid(vm::bbox3d{{-256, -256, 0}, {256, 256, 8}}, "wall")
          | kdl::value(),
        builder.createCone(
          vm::bbox3d{{0, 0, 0}, {128, 128, 256}},
          EdgeAlignedCircle{12},
          vm::axis::z,
          "wall")
          | kdl::value());
      const auto impact =
        GENERATE_COPY(std::optional<vm::vec3d>{}, std::optional{brush.bounds().center()});
      const auto seed = GENERATE(0u, 1u, 2u);

      const auto pieces = shatter(brush, impact, 32, seed) | kdl::value();

      CHECK(pieces.size() == 32);
      CHECK(std::ranges::all_of(pieces, [&](const auto& piece) {
        return brush.bounds().expand(0.001).contains(piece.bounds());
      }));

      const auto volumes = pieces | std::views::transform(volume);
      CHECK_THAT(
        std::accumulate(volumes.begin(), volumes.end(), 0.0),
        Catch::Matchers::WithinRel(volume(brush), 0.0001));
    }

    SECTION("A single piece is the brush itself")
    {
      CHECK(
        shatter(cube, std::nullopt, 1) == Result<std::vector<Brush>>{std::vector{cube}});
    }

    SECTION("The seed determines the pieces")
    {
      CHECK(shatter(cube, std::nullopt, 8, 1) == shatter(cube, std::nullopt, 8, 1));
      CHECK(shatter(cube, std::nullopt, 8, 1) != shatter(cube, std::nullopt, 8, 2));
    }

    SECTION("The outside keeps its material and the cuts get the given material")
    {
      const auto pieces = shatter(cube, std::nullopt, 8) | kdl::value();
      for (const auto& piece : pieces)
      {
        for (const auto& face : piece.faces())
        {
          const auto isOutside = std::ranges::any_of(
            cube.faces(), [&](const auto& f) { return f.coplanarWith(face.boundary()); });
          CHECK(face.materialName() == (isOutside ? "wall" : "rock"));
        }
      }
    }

    SECTION("The outside keeps its UVs and the cuts get the given UV attributes")
    {
      const auto pieces = shatter(cube, std::nullopt, 8) | kdl::value();
      for (const auto& piece : pieces)
      {
        for (const auto& face : piece.faces())
        {
          const auto original = std::ranges::find_if(
            cube.faces(), [&](const auto& f) { return f.coplanarWith(face.boundary()); });
          if (original == cube.faces().end())
          {
            CHECK(face.uvAttributes().scale == vm::vec2f{0.5f, 0.5f});
          }
          else
          {
            const auto point = face.center();
            CHECK(face.uvCoords(point) == original->uvCoords(point));
          }
        }
      }
    }

    SECTION("The cuts keep the contents of the brush")
    {
      auto brush = cube;
      for (auto& face : brush.faces())
      {
        face.setSurfaceAttributes({.contents = 8, .flags = 1});
      }

      const auto pieces = shatter(brush, std::nullopt, 8) | kdl::value();
      for (const auto& piece : pieces)
      {
        for (const auto& face : piece.faces())
        {
          CHECK(face.surfaceAttributes().contents == 8);
          CHECK(
            face.surfaceAttributes().flags.has_value()
            == (face.materialName() == "wall"));
        }
      }
    }

    SECTION("Pieces are smaller near the impact")
    {
      const auto impact = vm::vec3d{64, 0, 0};
      const auto pieces = shatter(cube, impact, 32) | kdl::value();

      const auto isNear = [&](const auto& piece) {
        return vm::distance(piece.bounds().center(), impact) < 64.0;
      };
      CHECK(std::ranges::count_if(pieces, isNear) > 20);
    }

    SECTION("Small brushes have fewer pieces")
    {
      const auto brush =
        builder.createCuboid(vm::bbox3d{{0, 0, 0}, {8, 8, 8}}, "wall") | kdl::value();
      const auto pieces = shatter(brush, std::nullopt, 128) | kdl::value();
      CHECK(pieces.size() > 1);
      CHECK(pieces.size() < 32);

      const auto tinyBrush =
        builder.createCuboid(vm::bbox3d{{0, 0, 0}, {2, 2, 2}}, "wall") | kdl::value();
      CHECK(
        shatter(tinyBrush, std::nullopt, 128)
        == Result<std::vector<Brush>>{std::vector{tinyBrush}});
    }
  }
}

} // namespace tb::mdl
