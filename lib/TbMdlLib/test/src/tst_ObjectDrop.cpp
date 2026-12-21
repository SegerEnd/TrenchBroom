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


#include "mdl/CatchConfig.h"
#include "mdl/ObjectDrop.h"

#include "vm/bbox.h"
#include "vm/mat.h"
#include "vm/vec.h"

#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

namespace tb::mdl
{
namespace
{

std::vector<vm::vec3d> corners(const vm::bbox3d& bounds)
{
  const auto vertices = bounds.vertices();
  return {vertices.begin(), vertices.end()};
}

} // namespace

TEST_CASE("ObjectDrop")
{
  using Catch::Matchers::WithinAbs;

  const auto worldBounds = vm::bbox3d{8192.0};
  const auto floor = DropObstacles{{corners({{-512, -512, -16}, {512, 512, 0}})}, {}};
  const auto cubeBounds = vm::bbox3d{{-16, -16, 64}, {16, 16, 96}};
  const auto cube = DropObject{{corners(cubeBounds)}};

  SECTION("dropObjects")
  {
    SECTION("Objects fall onto obstacles and onto each other")
    {
      const auto upperBounds = vm::bbox3d{{-16, -16, 128}, {16, 16, 160}};
      const auto frames =
        dropObjects({cube, {{corners(upperBounds)}}}, floor, worldBounds);

      REQUIRE(frames.size() > 10);
      CHECK(frames.front() == DropFrame(2, vm::mat4x4d::identity()));
      CHECK_THAT(cubeBounds.transform(frames.back()[0]).min.z(), WithinAbs(0.0, 0.25));
      CHECK_THAT(upperBounds.transform(frames.back()[1]).min.z(), WithinAbs(32.0, 0.5));
    }

    SECTION("Triangles stop objects from both sides")
    {
      const auto a = vm::vec3d{-512, -512, 0};
      const auto b = vm::vec3d{512, -512, 0};
      const auto c = vm::vec3d{0, 512, 0};
      for (const auto& triangle : {std::vector{a, b, c}, std::vector{a, c, b}})
      {
        const auto frames = dropObjects({cube}, {{}, triangle}, worldBounds);
        CHECK_THAT(cubeBounds.transform(frames.back()[0]).min.z(), WithinAbs(0.0, 0.25));
      }
    }

    SECTION("The parts of an object move as one")
    {
      // a lamp post: the arm would fall next to the post if it was loose
      const auto post = vm::bbox3d{{-16, -16, 8}, {16, 16, 136}};
      const auto arm = vm::bbox3d{{16, -4, 120}, {32, 4, 128}};
      const auto frames =
        dropObjects({{{corners(post), corners(arm)}}}, floor, worldBounds);

      CHECK_THAT(post.transform(frames.back()[0]).min.z(), WithinAbs(0.0, 0.25));
      CHECK_THAT(arm.transform(frames.back()[0]).min.z(), WithinAbs(112.0, 0.25));
    }

    SECTION("Objects only tip over if they can rotate")
    {
      const auto edge = DropObstacles{
        {corners({{0, -64, -16}, {64, 64, 32}}),
         corners({{-512, -512, -16}, {512, 512, 0}})},
        {}};
      auto object = DropObject{{corners({{-24, -8, 64}, {8, 8, 96}})}};

      const auto tippedOver = dropObjects({object}, edge, worldBounds).back()[0];
      CHECK(
        !vm::is_equal(vm::strip_translation(tippedOver), vm::mat4x4d::identity(), 0.1));

      object.canRotate = false;
      const auto upright = dropObjects({object}, edge, worldBounds).back()[0];
      CHECK(vm::strip_translation(upright) == vm::mat4x4d::identity());
    }

    SECTION("Objects start with their velocity")
    {
      const auto object = DropObject{{corners(cubeBounds)}, true, {200, 0, 0}};
      const auto frames = dropObjects({object}, floor, worldBounds);

      CHECK(cubeBounds.transform(frames.back()[0]).center().x() > 16.0);
    }

    SECTION("Objects that fall out of the world go back to where they were")
    {
      const auto outside = DropObject{{corners({{1024, 0, 64}, {1056, 32, 96}})}};
      const auto frame = dropObjects({outside, cube}, floor, worldBounds).back();

      CHECK(frame[0] == vm::mat4x4d::identity());
      CHECK_THAT(cubeBounds.transform(frame[1]).min.z(), WithinAbs(0.0, 0.25));
    }

    SECTION("Slivers and flat objects fall too")
    {
      const auto sliver = corners({{0, 0, 32}, {0.02, 0.02, 32.02}});
      const auto sheet = corners({{-64, -64, 16}, {64, 64, 16}});
      const auto frame =
        dropObjects({{{sliver}}, {{sheet}}, cube}, floor, worldBounds).back();

      CHECK_THAT(frame[1][3][2], WithinAbs(-16.0, 0.25));
      CHECK_THAT(cubeBounds.transform(frame[2]).min.z(), WithinAbs(0.0, 0.25));
    }

    SECTION("Nothing to drop")
    {
      CHECK(dropObjects({}, floor, worldBounds).size() == 1);
    }
  }
}

} // namespace tb::mdl
