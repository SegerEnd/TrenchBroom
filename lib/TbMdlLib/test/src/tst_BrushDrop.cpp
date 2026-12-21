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
#include "mdl/BrushDrop.h"
#include "mdl/BrushFace.h"
#include "mdl/CatchConfig.h"
#include "mdl/MapFormat.h"

#include "kd/result.h"

#include "vm/bbox.h"
#include "vm/mat.h"
#include "vm/vec.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

namespace tb::mdl
{

TEST_CASE("BrushDrop")
{
  using Catch::Matchers::WithinAbs;

  const auto worldBounds = vm::bbox3d{8192.0};
  const auto builder = BrushBuilder{MapFormat::Valve, worldBounds};
  const auto createCuboid = [&](const vm::bbox3d& bounds) {
    return builder.createCuboid(bounds, "material") | kdl::value();
  };

  const auto floor = createCuboid({{-512, -512, -16}, {512, 512, 0}});
  const auto cube = createCuboid({{-16, -16, 64}, {16, 16, 96}});

  SECTION("dropBrushes")
  {
    SECTION("Brushes fall onto obstacles and onto each other")
    {
      const auto upperCube = createCuboid({{-16, -16, 128}, {16, 16, 160}});
      const auto frames =
        dropBrushes({&cube, &upperCube}, {&floor}, worldBounds, {0, 0, 0}, 0.0);

      REQUIRE(frames.size() > 10);
      CHECK(frames.front() == DropFrame(2, vm::mat4x4d::identity()));

      const auto bounds = cube.bounds().transform(frames.back()[0]);
      const auto upperBounds = upperCube.bounds().transform(frames.back()[1]);
      CHECK_THAT(bounds.min.z(), WithinAbs(0.0, 0.25));
      CHECK_THAT(upperBounds.min.z(), WithinAbs(32.0, 0.5));
    }

    SECTION("Brushes keep their size")
    {
      const auto frames = dropBrushes({&cube}, {&floor}, worldBounds, {-8, 0, 0}, 200.0);

      auto movedCube = cube;
      REQUIRE(movedCube.transform(worldBounds, frames.back()[0], true).is_success());
      CHECK(movedCube.faceCount() == 6);
      for (const auto& face : movedCube.faces())
      {
        // any rotation changes the size a little because plane points are rounded
        CHECK_THAT(face.area(), WithinAbs(32.0 * 32.0, 2.0));
      }
    }

    SECTION("Brushes are pushed away from the origin")
    {
      const auto origin = cube.bounds().center() - vm::vec3d{32, 0, 0};
      const auto frames = dropBrushes({&cube}, {&floor}, worldBounds, origin, 200.0);

      CHECK(cube.bounds().transform(frames.back()[0]).center().x() > 16.0);
    }

    SECTION("The fall ends before a brush leaves the world")
    {
      const auto frames = dropBrushes({&cube}, {}, worldBounds, {0, 0, 0}, 0.0);

      const auto bounds = cube.bounds().transform(frames.back()[0]);
      CHECK(bounds.max.z() < 0.0);
      CHECK(worldBounds.contains(bounds));
    }

    SECTION("Slivers are too thin for the physics but don't break it")
    {
      const auto sliver = createCuboid({{0, 0, 0}, {0.02, 0.02, 0.02}});
      CHECK(
        dropBrushes({&cube}, {&floor, &sliver}, worldBounds, {0, 0, 0}, 0.0).size() > 10);
      CHECK(dropBrushes({&sliver}, {&floor}, worldBounds, {0, 0, 0}, 0.0).size() > 1);
    }

    SECTION("Nothing to drop")
    {
      CHECK(dropBrushes({}, {&floor}, worldBounds, {0, 0, 0}, 0.0).size() == 1);
    }
  }
}

} // namespace tb::mdl
