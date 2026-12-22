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


#include "mdl/FloorPlan.h"

#include "kd/ranges/to.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <ranges>

namespace tb::mdl
{
namespace
{

constexpr auto Epsilon = 1e-6;

double cross(const vm::vec2d& lhs, const vm::vec2d& rhs)
{
  return lhs.x() * rhs.y() - lhs.y() * rhs.x();
}

struct Segment
{
  vm::vec2d start;
  vm::vec2d end;
};

/** Whether the point is inside the polygon, by more than the given margin. */
bool isInside(
  const std::vector<vm::vec2d>& polygon, const vm::vec2d& point, const double margin)
{
  for (size_t i = 0; i < polygon.size(); ++i)
  {
    const auto& a = polygon[i];
    const auto edge = polygon[(i + 1) % polygon.size()] - a;
    if (cross(edge, point - a) <= margin * vm::length(edge))
    {
      return false;
    }
  }
  return true;
}

std::vector<Segment> edgesOf(const std::vector<std::vector<vm::vec2d>>& loops)
{
  auto result = std::vector<Segment>{};
  for (const auto& loop : loops)
  {
    for (size_t i = 0; i < loop.size(); ++i)
    {
      result.push_back({loop[i], loop[(i + 1) % loop.size()]});
    }
  }
  return result;
}

/**
 * Where an edge meets the other edges and their corners, as fractions of the way from
 * its start to its end.
 */
std::vector<double> findSplits(const std::vector<Segment>& edges, const size_t self)
{
  const auto& [a, b] = edges[self];
  const auto ab = b - a;
  const auto length2 = vm::dot(ab, ab);

  auto result = std::vector<double>{0.0, 1.0};
  for (size_t i = 0; i < edges.size(); ++i)
  {
    if (i == self)
    {
      continue;
    }

    const auto& c = edges[i].start;
    const auto cd = edges[i].end - c;

    // a corner on the edge
    if (
      const auto s = vm::dot(c - a, ab) / length2;
      s > 0.0 && s < 1.0 && std::abs(cross(ab, c - a)) < Epsilon * std::sqrt(length2))
    {
      result.push_back(s);
    }

    // an edge that crosses the edge
    if (const auto denominator = cross(ab, cd); std::abs(denominator) > Epsilon)
    {
      const auto s = cross(c - a, cd) / denominator;
      const auto u = cross(c - a, ab) / denominator;
      if (s > 0.0 && s < 1.0 && u > 0.0 && u < 1.0)
      {
        result.push_back(s);
      }
    }
  }

  std::ranges::sort(result);
  return result;
}

/**
 * The parts of the edges that the area lies along: the given function says whether a
 * point just beside a part, on the side where an edge would have the area, is in it.
 */
std::vector<Segment> findOutlineSegments(
  const std::vector<Segment>& edges, const std::function<bool(const Segment&)>& isAlong)
{
  auto result = std::vector<Segment>{};
  for (size_t i = 0; i < edges.size(); ++i)
  {
    const auto& [a, b] = edges[i];
    const auto splits = findSplits(edges, i);
    for (size_t j = 0; j + 1 < splits.size(); ++j)
    {
      const auto segment = Segment{
        vm::mix(a, b, vm::vec2d::fill(splits[j])),
        vm::mix(a, b, vm::vec2d::fill(splits[j + 1]))};
      // edges can lie on top of each other
      const auto isDuplicate = std::ranges::any_of(result, [&](const auto& other) {
        return vm::distance(other.start, segment.start) < Epsilon
               && vm::distance(other.end, segment.end) < Epsilon;
      });
      if (
        vm::distance(segment.start, segment.end) >= Epsilon && !isDuplicate
        && isAlong(segment))
      {
        result.push_back(segment);
      }
    }
  }
  return result;
}

/** A point just beside the middle of a segment, on its left or on its right. */
vm::vec2d beside(const Segment& segment, const double side)
{
  return besideWall(segment.start, segment.end, side * 1e-3);
}

/** Removes corners where the loop goes straight on. */
std::vector<vm::vec2d> removeStraightCorners(std::vector<vm::vec2d> loop)
{
  for (size_t i = 0; i < loop.size() && loop.size() > 2;)
  {
    const auto& prev = loop[(i + loop.size() - 1) % loop.size()];
    const auto& next = loop[(i + 1) % loop.size()];
    const auto in = loop[i] - prev;
    const auto out = next - loop[i];
    if (std::abs(cross(in, out)) < Epsilon * vm::length(in) * vm::length(out))
    {
      loop.erase(loop.begin() + std::ptrdiff_t(i));
      i = 0;
    }
    else
    {
      ++i;
    }
  }
  return loop;
}


/** Joins the segments of an outline into loops. */
std::vector<std::vector<vm::vec2d>> traceLoops(std::vector<Segment> segments)
{
  auto result = std::vector<std::vector<vm::vec2d>>{};
  while (!segments.empty())
  {
    auto loop = std::vector<vm::vec2d>{};
    auto segment = segments.back();
    segments.pop_back();
    while (true)
    {
      loop.push_back(segment.start);

      // where loops touch, turn left the most so that the loops stay apart
      const auto direction = vm::normalize(segment.end - segment.start);
      auto next = std::optional<size_t>{};
      auto bestTurn = -4.0;
      for (size_t i = 0; i < segments.size(); ++i)
      {
        if (vm::distance(segments[i].start, segment.end) < Epsilon)
        {
          const auto out = vm::normalize(segments[i].end - segments[i].start);
          const auto turn = std::atan2(cross(direction, out), vm::dot(direction, out));
          if (turn > bestTurn)
          {
            bestTurn = turn;
            next = i;
          }
        }
      }

      if (!next)
      {
        break;
      }
      segment = segments[*next];
      segments.erase(segments.begin() + std::ptrdiff_t(*next));
    }

    if (
      auto simplified = removeStraightCorners(std::move(loop));
      simplified.size() > 2 && std::abs(signedArea(simplified)) > Epsilon)
    {
      result.push_back(std::move(simplified));
    }
  }
  return result;
}

} // namespace

std::vector<std::vector<vm::vec2d>> computeFloorPlan(
  const std::vector<std::vector<vm::vec2d>>& polygons)
{
  // the outer side of a counter-clockwise polygon is on the right
  return traceLoops(findOutlineSegments(edgesOf(polygons), [&](const auto& segment) {
    return std::ranges::none_of(polygons, [&](const auto& polygon) {
      return isInside(polygon, beside(segment, -1.0), 5e-4);
    });
  }));
}

std::vector<std::vector<vm::vec2d>> subtractFloorPlan(
  const std::vector<std::vector<vm::vec2d>>& lhs,
  const std::vector<std::vector<vm::vec2d>>& rhs)
{
  // the area lies along the edges of lhs outside of rhs, and along the edges of rhs
  // inside of lhs, turned around
  auto edges = edgesOf(lhs);
  for (const auto& [start, end] : edgesOf(rhs))
  {
    edges.push_back({end, start});
  }
  return traceLoops(findOutlineSegments(edges, [&](const auto& segment) {
    const auto inside = beside(segment, 1.0);
    return floorPlanContains(lhs, inside) && !floorPlanContains(rhs, inside);
  }));
}

bool floorPlanContains(
  const std::vector<std::vector<vm::vec2d>>& floorPlan, const vm::vec2d& point)
{
  // count the walls that a ray from the point towards +X crosses; every wall counts
  // the same way at either end, unlike vm::polygon_contains_point, which allows for
  // rounding errors
  auto result = false;
  for (const auto& [start, end] : edgesOf(floorPlan))
  {
    if (
      (start.y() > point.y()) != (end.y() > point.y())
      && point.x() < start.x()
                       + (point.y() - start.y()) * (end.x() - start.x())
                           / (end.y() - start.y()))
    {
      result = !result;
    }
  }
  return result;
}

std::vector<std::vector<std::vector<vm::vec2d>>> splitFloorPlan(
  const std::vector<std::vector<vm::vec2d>>& floorPlan)
{
  const auto parts = floorPlan
                     | std::views::filter([](const auto& loop) { return signedArea(loop) > 0.0; })
                     | kdl::ranges::to<std::vector>();

  auto result = parts | std::views::transform([](const auto& part) {
                  return std::vector<std::vector<vm::vec2d>>{part};
                })
                | kdl::ranges::to<std::vector>();
  for (const auto& hole : floorPlan)
  {
    if (signedArea(hole) < 0.0)
    {
      // a hole belongs to the smallest part around it, and the part is on its left
      const auto inside = beside({hole[0], hole[1]}, 1.0);
      auto smallest = std::optional<size_t>{};
      for (size_t i = 0; i < parts.size(); ++i)
      {
        if (
          floorPlanContains({parts[i]}, inside)
          && (!smallest || signedArea(parts[i]) < signedArea(parts[*smallest])))
        {
          smallest = i;
        }
      }
      if (smallest)
      {
        result[*smallest].push_back(hole);
      }
    }
  }
  return result;
}

std::vector<std::vector<vm::vec2d>> fillFloorPlan(
  const std::vector<std::vector<vm::vec2d>>& floorPlan)
{
  // a part inside of another one is inside one of its holes
  const auto parts = splitFloorPlan(floorPlan)
                     | std::views::transform([](const auto& loops) { return loops.front(); })
                     | kdl::ranges::to<std::vector>();
  return parts | std::views::filter([&](const auto& part) {
           const auto inside = beside({part[0], part[1]}, 1.0);
           return std::ranges::none_of(parts, [&](const auto& other) {
             return &other != &part && floorPlanContains({other}, inside);
           });
         })
         | kdl::ranges::to<std::vector>();
}

vm::vec2d besideWall(const vm::vec2d& start, const vm::vec2d& end, const double distance)
{
  const auto direction = vm::normalize(end - start);
  return (start + end) / 2.0 + vm::vec2d{-direction.y(), direction.x()} * distance;
}

double signedArea(const std::vector<vm::vec2d>& loop)
{
  auto result = 0.0;
  for (size_t i = 0; i < loop.size(); ++i)
  {
    result += cross(loop[i], loop[(i + 1) % loop.size()]);
  }
  return result / 2.0;
}

} // namespace tb::mdl
