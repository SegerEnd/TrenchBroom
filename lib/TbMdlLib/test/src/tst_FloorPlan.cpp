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
#include "mdl/FloorPlan.h"

#include "vm/vec.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{
namespace
{
using Polygon = std::vector<vm::vec2d>;

Polygon box(const double x0, const double y0, const double x1, const double y1)
{
  return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
}

/** A rectangle with the given center and size, turned by the given angle. */
Polygon turnedBox(const vm::vec2d& center, const vm::vec2d& size, const double angle)
{
  const auto u = vm::vec2d{std::cos(angle), std::sin(angle)} * size.x() / 2.0;
  const auto v = vm::vec2d{-std::sin(angle), std::cos(angle)} * size.y() / 2.0;
  return {center - u - v, center + u - v, center + u + v, center - u + v};
}

/** Whether the loops have the same corners in the same order, starting anywhere. */
bool isSameLoop(const Polygon& actual, const Polygon& expected)
{
  if (actual.size() != expected.size())
  {
    return false;
  }
  for (size_t offset = 0; offset < actual.size(); ++offset)
  {
    if (
      std::ranges::all_of(std::views::iota(size_t(0), actual.size()), [&](const auto i) {
        return vm::distance(actual[(i + offset) % actual.size()], expected[i]) < 1e-6;
      }))
    {
      return true;
    }
  }
  return false;
}

double cross(const vm::vec2d& lhs, const vm::vec2d& rhs)
{
  return lhs.x() * rhs.y() - lhs.y() * rhs.x();
}

bool isInsideConvex(const Polygon& polygon, const vm::vec2d& point)
{
  return std::ranges::all_of(
    std::views::iota(size_t(0), polygon.size()), [&](const auto i) {
      return cross(polygon[(i + 1) % polygon.size()] - polygon[i], point - polygon[i])
             > 0.0;
    });
}

/** Whether the loops go around the point an odd number of times. */
bool isInside(const std::vector<Polygon>& loops, const vm::vec2d& point)
{
  auto result = false;
  for (const auto& loop : loops)
  {
    for (size_t i = 0, j = loop.size() - 1; i < loop.size(); j = i++)
    {
      const auto& a = loop[i];
      const auto& b = loop[j];
      if (
        (a.y() > point.y()) != (b.y() > point.y())
        && point.x() < a.x() + (point.y() - a.y()) * (b.x() - a.x()) / (b.y() - a.y()))
      {
        result = !result;
      }
    }
  }
  return result;
}

double distanceToEdges(const std::vector<Polygon>& polygons, const vm::vec2d& point)
{
  auto result = std::numeric_limits<double>::max();
  for (const auto& polygon : polygons)
  {
    for (size_t i = 0; i < polygon.size(); ++i)
    {
      const auto& a = polygon[i];
      const auto ab = polygon[(i + 1) % polygon.size()] - a;
      const auto s = std::clamp(vm::dot(point - a, ab) / vm::dot(ab, ab), 0.0, 1.0);
      result = std::min(result, vm::distance(point, a + ab * s));
    }
  }
  return result;
}

/** The outline of random boxes, mostly at right angles, like the walls of buildings. */
std::vector<Polygon> randomFloorPlan(std::mt19937& rng, const size_t count)
{
  auto coordinate = std::uniform_int_distribution<int>{0, 16};
  auto length = std::uniform_int_distribution<int>{1, 8};
  auto angle = std::uniform_int_distribution<int>{0, 15};

  auto polygons = std::vector<Polygon>{};
  for (size_t i = 0; i < count; ++i)
  {
    const auto center = vm::vec2d{double(coordinate(rng)), double(coordinate(rng))};
    const auto size = vm::vec2d{double(length(rng)), double(length(rng))};
    const auto turn = i % 3 == 0 ? double(angle(rng)) * std::numbers::pi / 8.0 : 0.0;
    polygons.push_back(turnedBox(center * 16.0, size * 16.0, turn));
  }
  return computeFloorPlan(polygons);
}

bool hasStraightCorners(const Polygon& loop)
{
  return std::ranges::any_of(std::views::iota(size_t(0), loop.size()), [&](const auto i) {
    const auto& prev = loop[(i + loop.size() - 1) % loop.size()];
    const auto& next = loop[(i + 1) % loop.size()];
    return std::abs(cross(loop[i] - prev, next - loop[i])) < 1e-6;
  });
}

} // namespace

TEST_CASE("FloorPlan")
{
  SECTION("signedArea")
  {
    CHECK(signedArea(box(0, 0, 64, 32)) == 2048.0);
    CHECK(signedArea({{0, 0}, {0, 32}, {64, 32}, {64, 0}}) == -2048.0);
  }

  SECTION("computeFloorPlan")
  {
    SECTION("A single polygon is its own outline")
    {
      const auto plan = computeFloorPlan({box(0, 0, 64, 32)});
      REQUIRE(plan.size() == 1);
      CHECK(isSameLoop(plan[0], box(0, 0, 64, 32)));
    }

    SECTION("Polygons that share an edge merge into one")
    {
      const auto plan = computeFloorPlan({box(0, 0, 64, 32), box(64, 0, 128, 32)});
      REQUIRE(plan.size() == 1);
      CHECK(isSameLoop(plan[0], box(0, 0, 128, 32)));
    }

    SECTION("Overlapping polygons merge into one")
    {
      const auto plan = computeFloorPlan({box(0, 0, 128, 32), box(96, 0, 128, 96)});
      REQUIRE(plan.size() == 1);
      CHECK(
        isSameLoop(plan[0], {{0, 0}, {128, 0}, {128, 96}, {96, 96}, {96, 32}, {0, 32}}));
    }

    SECTION("Polygons that lie on top of each other merge into one")
    {
      const auto plan = computeFloorPlan({box(0, 0, 64, 32), box(0, 0, 64, 32)});
      REQUIRE(plan.size() == 1);
      CHECK(isSameLoop(plan[0], box(0, 0, 64, 32)));
    }

    SECTION("Walls around a room leave a hole")
    {
      const auto plan = computeFloorPlan(
        {box(0, 0, 256, 16),
         box(0, 176, 256, 192),
         box(0, 16, 16, 176),
         box(240, 16, 256, 176)});
      REQUIRE(plan.size() == 2);

      const auto outside = std::ranges::find_if(
        plan, [](const auto& loop) { return signedArea(loop) > 0.0; });
      const auto hole = std::ranges::find_if(
        plan, [](const auto& loop) { return signedArea(loop) < 0.0; });
      REQUIRE(outside != plan.end());
      REQUIRE(hole != plan.end());
      CHECK(isSameLoop(*outside, box(0, 0, 256, 192)));
      CHECK(isSameLoop(*hole, {{16, 16}, {16, 176}, {240, 176}, {240, 16}}));
    }

    SECTION("Polygons that are apart or touch at a corner stay apart")
    {
      CHECK(computeFloorPlan({box(0, 0, 64, 64), box(128, 0, 192, 64)}).size() == 2);
      CHECK(computeFloorPlan({box(0, 0, 64, 64), box(64, 64, 128, 128)}).size() == 2);
    }

    SECTION("Random polygons with any angle")
    {
      auto rng = std::mt19937{3};
      auto coordinate = std::uniform_int_distribution<int>{0, 16};
      auto length = std::uniform_int_distribution<int>{1, 8};
      auto angle = std::uniform_int_distribution<int>{0, 15};

      for (size_t n = 0; n < 300; ++n)
      {
        auto polygons = std::vector<Polygon>{};
        for (size_t i = 0, count = 1 + n % 8; i < count; ++i)
        {
          const auto center = vm::vec2d{double(coordinate(rng)), double(coordinate(rng))};
          const auto size = vm::vec2d{double(length(rng)), double(length(rng))};
          // mostly right angles, like walls
          const auto turn =
            n % 3 == 0 ? double(angle(rng)) * std::numbers::pi / 8.0 : 0.0;
          polygons.push_back(turnedBox(center * 16.0, size * 16.0, turn));
        }

        const auto plan = computeFloorPlan(polygons);
        for (const auto& loop : plan)
        {
          CHECK(!hasStraightCorners(loop));
        }

        for (auto x = -64.0; x < 384.0; x += 5.0)
        {
          for (auto y = -64.0; y < 384.0; y += 5.0)
          {
            const auto point = vm::vec2d{x + 0.31, y + 0.17};
            if (distanceToEdges(polygons, point) > 0.01)
            {
              const auto isCovered = std::ranges::any_of(
                polygons, [&](const auto& p) { return isInsideConvex(p, point); });
              CHECK(isInside(plan, point) == isCovered);
            }
          }
        }
      }
    }
  }

  SECTION("subtractFloorPlan")
  {
    SECTION("Taking off a corner leaves an L")
    {
      const auto plan = subtractFloorPlan({box(0, 0, 256, 256)}, {box(128, 128, 256, 256)});
      REQUIRE(plan.size() == 1);
      CHECK(isSameLoop(
        plan[0], {{0, 0}, {256, 0}, {256, 128}, {128, 128}, {128, 256}, {0, 256}}));
    }

    SECTION("Taking out the middle leaves a hole")
    {
      const auto plan = subtractFloorPlan({box(0, 0, 256, 256)}, {box(64, 64, 192, 192)});
      REQUIRE(plan.size() == 2);
      CHECK(isSameLoop(plan[0], box(0, 0, 256, 256)) != isSameLoop(plan[1], box(0, 0, 256, 256)));
      CHECK(signedArea(plan[0]) + signedArea(plan[1]) == 256.0 * 256.0 - 128.0 * 128.0);
    }

    SECTION("Taking away all of it or nothing")
    {
      CHECK(subtractFloorPlan({box(0, 0, 64, 64)}, {box(0, 0, 64, 64)}).empty());
      CHECK(subtractFloorPlan({box(0, 0, 64, 64)}, {box(-8, -8, 72, 72)}).empty());

      const auto plan = subtractFloorPlan({box(0, 0, 64, 64)}, {box(64, 0, 128, 64)});
      REQUIRE(plan.size() == 1);
      CHECK(isSameLoop(plan[0], box(0, 0, 64, 64)));
    }

    SECTION("Random floor plans")
    {
      auto rng = std::mt19937{5};
      for (size_t n = 0; n < 200; ++n)
      {
        const auto lhs = randomFloorPlan(rng, 1 + n % 6);
        const auto rhs = randomFloorPlan(rng, 1 + n % 4);
        const auto plan = subtractFloorPlan(lhs, rhs);
        for (const auto& loop : plan)
        {
          CHECK(!hasStraightCorners(loop));
        }

        for (auto x = -64.0; x < 384.0; x += 7.0)
        {
          for (auto y = -64.0; y < 384.0; y += 7.0)
          {
            const auto point = vm::vec2d{x + 0.31, y + 0.17};
            if (distanceToEdges(lhs, point) > 0.01 && distanceToEdges(rhs, point) > 0.01)
            {
              CHECK(
                isInside(plan, point) == (isInside(lhs, point) && !isInside(rhs, point)));
            }
          }
        }
      }
    }
  }

  SECTION("floorPlanContains")
  {
    const auto plan = computeFloorPlan(
      {box(0, 0, 256, 16), box(0, 176, 256, 192), box(0, 16, 16, 176), box(240, 16, 256, 176)});
    CHECK(floorPlanContains(plan, {8, 96}));
    CHECK_FALSE(floorPlanContains(plan, {128, 96}));
    CHECK_FALSE(floorPlanContains(plan, {300, 96}));
  }

  SECTION("splitFloorPlan and fillFloorPlan")
  {
    // a building with a room, a building in that room, and one apart from them
    const auto plan = computeFloorPlan(
      {box(0, 0, 256, 16),
       box(0, 176, 256, 192),
       box(0, 16, 16, 176),
       box(240, 16, 256, 176),
       box(64, 64, 128, 128),
       box(512, 0, 576, 64)});
    REQUIRE(plan.size() == 4);

    const auto parts = splitFloorPlan(plan);
    REQUIRE(parts.size() == 3);
    const auto withHole = std::ranges::find_if(parts, [](const auto& part) {
      return isSameLoop(part.front(), box(0, 0, 256, 192));
    });
    REQUIRE(withHole != parts.end());
    CHECK(withHole->size() == 2);
    CHECK(std::ranges::count_if(parts, [](const auto& part) { return part.size() == 1; }) == 2);

    const auto filled = fillFloorPlan(plan);
    REQUIRE(filled.size() == 2);
    CHECK(std::ranges::any_of(
      filled, [](const auto& loop) { return isSameLoop(loop, box(0, 0, 256, 192)); }));
    CHECK(std::ranges::any_of(
      filled, [](const auto& loop) { return isSameLoop(loop, box(512, 0, 576, 64)); }));
  }
}

} // namespace tb::mdl
