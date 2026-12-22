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
#include "mdl/RoofSkeleton.h"

#include "kd/result.h"

#include "vm/approx.h"
#include "vm/vec.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <random>
#include <ranges>
#include <set>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{
namespace
{
using Loops = std::vector<std::vector<vm::vec2d>>;

double cross(const vm::vec2d& o, const vm::vec2d& a, const vm::vec2d& b)
{
  return (a.x() - o.x()) * (b.y() - o.y()) - (a.y() - o.y()) * (b.x() - o.x());
}

double area(const std::vector<vm::vec2d>& polygon)
{
  auto result = 0.0;
  for (size_t i = 1; i + 1 < polygon.size(); ++i)
  {
    result += cross(polygon[0], polygon[i], polygon[i + 1]);
  }
  return result / 2.0;
}

double area(const Loops& loops)
{
  auto result = 0.0;
  for (const auto& loop : loops)
  {
    result += area(loop);
  }
  return result;
}

/** The corners of a band in the floor plan, without repeated corners. */
std::vector<vm::vec2d> outline(const RoofBand& band)
{
  auto result = std::vector<vm::vec2d>{};
  for (const auto& corner : band.corners)
  {
    if (result.empty() || vm::distance(result.back(), corner.xy()) > 1e-9)
    {
      result.push_back(corner.xy());
    }
  }
  if (result.size() > 1 && vm::distance(result.front(), result.back()) < 1e-9)
  {
    result.pop_back();
  }
  return result;
}

bool isConvex(const std::vector<vm::vec2d>& polygon)
{
  const auto n = polygon.size();
  return std::ranges::all_of(std::views::iota(size_t(0), n), [&](const auto i) {
    return cross(polygon[(i + n - 1) % n], polygon[i], polygon[(i + 1) % n]) > -1e-6;
  });
}

bool strictlyContains(const std::vector<vm::vec2d>& polygon, const vm::vec2d& point)
{
  const auto n = polygon.size();
  return n > 2 && std::ranges::all_of(std::views::iota(size_t(0), n), [&](const auto i) {
           return cross(polygon[i], polygon[(i + 1) % n], point) > 1e-9;
         });
}

bool contains(const Loops& loops, const vm::vec2d& point)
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

vm::vec2d wallStart(const Loops& loops, size_t wall, const size_t offset = 0)
{
  for (const auto& loop : loops)
  {
    if (wall < loop.size())
    {
      return loop[(wall + offset) % loop.size()];
    }
    wall -= loop.size();
  }
  return {};
}

/** The time at which a wall moving at speed 1 reaches a point. */
double timeAt(const Loops& loops, const size_t wall, const vm::vec2d& point)
{
  const auto start = wallStart(loops, wall);
  const auto direction = vm::normalize(wallStart(loops, wall, 1) - start);
  return cross(start, start + direction, point);
}

/** The time at the point, if exactly one band contains it. */
double roofTime(
  const Loops& loops, const std::vector<RoofBand>& bands, const vm::vec2d& point)
{
  auto result = std::numeric_limits<double>::quiet_NaN();
  auto count = 0;
  for (const auto& band : bands)
  {
    if (strictlyContains(outline(band), point))
    {
      result = timeAt(loops, band.wall, point);
      ++count;
    }
  }
  return count == 1 ? result : std::numeric_limits<double>::quiet_NaN();
}

/**
 * The hip roof of a floor plan with only right angles is the distance to the nearest
 * wall, measured as half the size of the largest square around the point that fits in.
 */
double squareDistance(const Loops& loops, const vm::vec2d& point)
{
  auto result = std::numeric_limits<double>::max();
  for (const auto& loop : loops)
  {
    for (size_t i = 0; i < loop.size(); ++i)
    {
      const auto a = vm::min(loop[i], loop[(i + 1) % loop.size()]);
      const auto b = vm::max(loop[i], loop[(i + 1) % loop.size()]);
      const auto dx = std::max({a.x() - point.x(), 0.0, point.x() - b.x()});
      const auto dy = std::max({a.y() - point.y(), 0.0, point.y() - b.y()});
      result = std::min(result, std::max(dx, dy));
    }
  }
  return result;
}

/**
 * A random floor plan made of connected cells of the given size. Holes become courtyards.
 * Plans where two cells touch only at a corner are skipped.
 */
Loops randomPlan(std::mt19937& rng, const size_t cellCount, const double cellSize)
{
  using Cell = std::pair<int, int>;
  const auto offsets = std::vector<Cell>{{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

  while (true)
  {
    auto cells = std::set<Cell>{{0, 0}};
    while (cells.size() < cellCount)
    {
      auto it = cells.begin();
      std::advance(it, std::uniform_int_distribution<size_t>{0, cells.size() - 1}(rng));
      const auto [dx, dy] = offsets[std::uniform_int_distribution<size_t>{0, 3}(rng)];
      cells.insert({it->first + dx, it->second + dy});
    }

    const auto in = [&](const int x, const int y) { return cells.contains({x, y}); };
    const auto pinched = std::ranges::any_of(cells, [&](const auto& cell) {
      const auto [x, y] = cell;
      return std::ranges::any_of(
        std::vector<Cell>{{0, 0}, {-1, 0}, {0, -1}, {-1, -1}}, [&](const auto& o) {
          const auto [ox, oy] = Cell{x + o.first, y + o.second};
          return in(ox, oy) == in(ox + 1, oy + 1) && in(ox + 1, oy) == in(ox, oy + 1)
                 && in(ox, oy) != in(ox + 1, oy);
        });
    });
    if (pinched)
    {
      continue;
    }

    // every side between a cell and the outside, with the cell on its left
    auto next = std::map<Cell, Cell>{};
    for (const auto& [x, y] : cells)
    {
      if (!in(x, y - 1))
        next[{x, y}] = {x + 1, y};
      if (!in(x + 1, y))
        next[{x + 1, y}] = {x + 1, y + 1};
      if (!in(x, y + 1))
        next[{x + 1, y + 1}] = {x, y + 1};
      if (!in(x - 1, y))
        next[{x, y + 1}] = {x, y};
    }

    auto loops = Loops{};
    while (!next.empty())
    {
      auto points = std::vector<Cell>{};
      for (auto p = next.begin()->first; next.contains(p);)
      {
        points.push_back(p);
        const auto q = next[p];
        next.erase(p);
        p = q;
      }

      auto& loop = loops.emplace_back();
      for (size_t i = 0; i < points.size(); ++i)
      {
        const auto& [px, py] = points[(i + points.size() - 1) % points.size()];
        const auto& [x, y] = points[i];
        const auto& [nx, ny] = points[(i + 1) % points.size()];
        if ((x - px) * (ny - y) != (y - py) * (nx - x))
        {
          loop.push_back(vm::vec2d{double(x), double(y)} * cellSize);
        }
      }
    }
    return loops;
  }
}

/** Cuts off some outer corners at 45 degrees. */
std::vector<vm::vec2d> chamfer(
  std::mt19937& rng, const std::vector<vm::vec2d>& loop, const double size)
{
  auto result = std::vector<vm::vec2d>{};
  for (size_t i = 0; i < loop.size(); ++i)
  {
    const auto& prev = loop[(i + loop.size() - 1) % loop.size()];
    const auto& point = loop[i];
    const auto& next = loop[(i + 1) % loop.size()];
    if (
      cross(prev, point, next) > 0.0 && vm::distance(prev, point) > 2.0 * size
      && vm::distance(next, point) > 2.0 * size && std::bernoulli_distribution{0.5}(rng))
    {
      result.push_back(point + vm::normalize(prev - point) * size);
      result.push_back(point + vm::normalize(next - point) * size);
    }
    else
    {
      result.push_back(point);
    }
  }
  return result;
}

void checkBands(const Loops& loops, const std::vector<RoofBand>& bands)
{
  auto bandArea = 0.0;
  for (const auto& band : bands)
  {
    const auto polygon = outline(band);
    CHECK(isConvex(polygon));
    CHECK(area(polygon) > 0.0);
    bandArea += area(polygon);

    // the band rises away from its wall
    for (const auto& corner : band.corners)
    {
      CHECK(corner.z() == vm::approx{timeAt(loops, band.wall, corner.xy()), 1e-6});
    }
  }
  CHECK(bandArea == vm::approx{area(loops), 1e-6});
}

} // namespace

TEST_CASE("RoofSkeleton")
{
  SECTION("computeRoofBands")
  {
    SECTION("A rectangle gets a hip roof with one band per wall")
    {
      const auto loops = Loops{{{0, 0}, {256, 0}, {256, 128}, {0, 128}}};
      const auto bands = computeRoofBands(loops) | kdl::value();

      CHECK(bands.size() == 4);
      checkBands(loops, bands);
      CHECK(roofTime(loops, bands, {128, 63}) == vm::approx{63.0});
      CHECK(roofTime(loops, bands, {10, 64}) == vm::approx{10.0});
    }

    SECTION("Walls with speed 0 become gables")
    {
      const auto loops = Loops{{{0, 0}, {256, 0}, {256, 128}, {0, 128}}};
      const auto bands = computeRoofBands(loops, {1, 0, 1, 0}) | kdl::value();

      CHECK(bands.size() == 2);
      checkBands(loops, bands);
      CHECK(roofTime(loops, bands, {1, 63}) == vm::approx{63.0});
    }

    SECTION("A regular polygon gets a pyramid")
    {
      auto loop = std::vector<vm::vec2d>{};
      for (size_t i = 0; i < 8; ++i)
      {
        const auto angle = double(i) * std::numbers::pi / 4.0;
        loop.push_back(vm::vec2d{std::cos(angle), std::sin(angle)} * 100.0);
      }
      const auto loops = Loops{loop};
      const auto bands = computeRoofBands(loops) | kdl::value();

      CHECK(bands.size() == 8);
      checkBands(loops, bands);
      CHECK(
        roofTime(loops, bands, {0.01, 0.02})
        == vm::approx{100.0 * std::cos(std::numbers::pi / 8.0), 0.1});
    }

    SECTION("A courtyard is a hole in the floor plan")
    {
      const auto loops = Loops{
        {{0, 0}, {384, 0}, {384, 384}, {0, 384}},
        {{128, 128}, {128, 256}, {256, 256}, {256, 128}}};
      const auto bands = computeRoofBands(loops) | kdl::value();

      CHECK(bands.size() == 8);
      checkBands(loops, bands);
      CHECK(roofTime(loops, bands, {63, 200}) == vm::approx{63.0});
      CHECK(roofTime(loops, bands, {200, 65}) == vm::approx{63.0});
    }

    SECTION("A narrow wing ends in a ridge while the rest goes on")
    {
      const auto loops =
        Loops{{{0, 112}, {0, -80}, {48, -80}, {48, 0}, {144, 0}, {144, 112}}};
      const auto bands = computeRoofBands(loops) | kdl::value();

      checkBands(loops, bands);
      CHECK(roofTime(loops, bands, {24.5, -40}) == vm::approx{23.5});
      CHECK(roofTime(loops, bands, {72, 56.5}) == vm::approx{55.5});
    }

    SECTION("Walls that end up on one line move on together")
    {
      // when the wing on the left ends, the walls above and below it lie on one line
      const auto loops = Loops{
        {{-64, 96},
         {-64, 16},
         {0, 16},
         {0, 0},
         {96, 0},
         {96, -96},
         {240, -96},
         {240, 32},
         {160, 32},
         {160, 112},
         {0, 112},
         {0, 96}}};
      const auto bands = computeRoofBands(loops) | kdl::value();

      checkBands(loops, bands);
      for (int x = -64; x < 240; x += 4)
      {
        for (int y = -96; y < 112; y += 4)
        {
          const auto point = vm::vec2d{x + 0.37, y + 0.29};
          if (contains(loops, point))
          {
            CHECK(
              roofTime(loops, bands, point)
              == vm::approx{squareDistance(loops, point), 1e-6});
          }
        }
      }
    }

    SECTION("Random floor plans with right angles get the square distance roof")
    {
      auto rng = std::mt19937{1};
      for (size_t i = 0; i < 200; ++i)
      {
        const auto loops = randomPlan(rng, 4 + i % 20, 32.0);
        const auto bands = computeRoofBands(loops) | kdl::value();
        checkBands(loops, bands);

        for (int x = -640; x < 640; x += 16)
        {
          for (int y = -640; y < 640; y += 16)
          {
            const auto point = vm::vec2d{x + 0.37, y + 0.29};
            if (contains(loops, point))
            {
              CHECK(
                roofTime(loops, bands, point)
                == vm::approx{squareDistance(loops, point), 1e-6});
            }
          }
        }
      }
    }

    SECTION("Random floor plans with diagonal walls are covered exactly once")
    {
      auto rng = std::mt19937{2};
      for (size_t i = 0; i < 200; ++i)
      {
        auto loops = randomPlan(rng, 4 + i % 20, 32.0);
        loops.front() = chamfer(rng, loops.front(), 16.0 * double(1 + i % 2));
        const auto bands = computeRoofBands(loops) | kdl::value();
        checkBands(loops, bands);

        for (int x = -640; x < 640; x += 16)
        {
          for (int y = -640; y < 640; y += 16)
          {
            const auto point = vm::vec2d{x + 0.37, y + 0.29};
            if (contains(loops, point))
            {
              CHECK(!std::isnan(roofTime(loops, bands, point)));
            }
          }
        }
      }
    }
  }
}

} // namespace tb::mdl
