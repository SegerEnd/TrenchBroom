/*
 Copyright (C) 2010 Kristian Duske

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

#include "mdl/BrushBuilder.h"

#include "mdl/BasicShapes.h"
#include "mdl/Brush.h"
#include "mdl/BrushFace.h"
#include "mdl/RoofSkeleton.h"

#include "kd/contracts.h"
#include "kd/range_utils.h"
#include "kd/ranges/concat_view.h"
#include "kd/ranges/to.h"
#include "kd/result.h"
#include "kd/result_fold.h"
#include "kd/vector_utils.h"

#include "vm/intersection.h"
#include "vm/line.h"
#include "vm/mat.h"
#include "vm/mat_ext.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <optional>
#include <ranges>
#include <string>
#include <tuple>
#include <utility>

namespace tb::mdl
{
namespace
{

auto makeEdgeAlignedCircle(const size_t numSides, const vm::bbox2d& bounds)
{
  contract_pre(numSides > 2);

  const auto transform = vm::translation_matrix(bounds.min)
                         * vm::scaling_matrix(bounds.size())
                         * vm::translation_matrix(vm::vec2d{0.5, 0.5})
                         * vm::scaling_matrix(vm::vec2d{0.5, 0.5});

  auto vertices = std::vector<vm::vec2d>{};
  for (size_t i = 0; i < numSides; ++i)
  {
    const auto angle =
      (double(i) + 0.5) * vm::Cd::two_pi() / double(numSides) - vm::Cd::half_pi();
    const auto a = vm::Cd::pi() / double(numSides); // Half angle
    const auto ca = std::cos(a);
    const auto x = std::cos(angle) / ca;
    const auto y = std::sin(angle) / ca;
    vertices.emplace_back(x, y);
  }
  return transform * vertices;
}

auto makeVertexAlignedCircle(const size_t numSides, const vm::bbox2d& bounds)
{
  contract_pre(numSides > 2);

  const auto transform = vm::translation_matrix(bounds.min)
                         * vm::scaling_matrix(bounds.size())
                         * vm::translation_matrix(vm::vec2d{0.5, 0.5})
                         * vm::scaling_matrix(vm::vec2d{0.5, 0.5});

  auto vertices = std::vector<vm::vec2d>{};
  for (size_t i = 0; i < numSides; ++i)
  {
    const auto angle =
      double(i) * vm::Cd::two_pi() / double(numSides) - vm::Cd::half_pi();
    const auto x = std::cos(angle);
    const auto y = std::sin(angle);
    vertices.emplace_back(x, y);
  }
  return transform * vertices;
}

auto makeScalableCircle(const size_t precision, const vm::bbox2d& bounds)
{
  auto vertices = std::vector<vm::vec2d>{
    {-0.25, +1.00},
    {-0.75, +0.75},
    {-1.00, +0.25},
    {-1.00, -0.25},
    {-0.75, -0.75},
    {-0.25, -1.00},
    {+0.25, -1.00},
    {+0.75, -0.75},
    {+1.00, -0.25},
    {+1.00, +0.25},
    {+0.75, +0.75},
    {+0.25, +1.00},
  };

  // Clip off each corner to get a scalable unit circle with double the vertices
  for (size_t i = 0; i < precision; ++i)
  {

    const auto previousVertices = std::exchange(vertices, std::vector<vm::vec2d>{});
    const auto count = previousVertices.size();
    for (size_t j = 0; j < previousVertices.size(); ++j)
    {
      const auto prev = previousVertices[(j + count - 1) % count];
      const auto cur = previousVertices[j];
      const auto next = previousVertices[(j + 1) % count];

      vertices.push_back(prev + (cur - prev) * 0.75);
      vertices.push_back(cur + (next - cur) * 0.25);
    }
  }

  const auto size = bounds.size();
  const auto minSize = vm::min(size.x(), size.y());
  const auto squareSize = vm::vec2d::fill(minSize);

  vertices = vm::scaling_matrix(squareSize) * vm::translation_matrix(vm::vec2d{0.5, 0.5})
             * vm::scaling_matrix(vm::vec2d{0.5, 0.5}) * vertices;

  // Stretch the circle to fit the bounds by moving the right half and the top half
  // instead of uniformly scaling all vertices
  const auto offset = vm::vec2d{
    vm::max(size.x() - size.y(), 0.0),
    vm::max(size.y() - size.x(), 0.0),
  };

  for (auto& v : vertices)
  {
    if (v.x() > minSize / 2.0)
    {
      v = vm::vec2d{v.x() + offset.x(), v.y()};
    }
    if (v.y() > minSize / 2.0)
    {
      v = vm::vec2d{v.x(), v.y() + offset.y()};
    }
  }

  return vm::translation_matrix(bounds.min) * vertices;
}

auto makeCircle(const CircleShape& circleShape, const vm::bbox2d& bounds)
{

  return std::visit(
    kdl::overload(
      [&](const EdgeAlignedCircle& edgeAligned) {
        return makeEdgeAlignedCircle(edgeAligned.numSides, bounds);
      },
      [&](const VertexAlignedCircle& vertexAligned) {
        return makeVertexAlignedCircle(vertexAligned.numSides, bounds);
      },
      [&](const ScalableCircle& scalable) {
        return makeScalableCircle(scalable.precision, bounds);
      }),
    circleShape);
}

auto makeCylinder(const CircleShape& circleShape, const vm::bbox3d& boundsXY)
{
  auto vertices = std::vector<vm::vec3d>{};
  for (const auto& v : makeCircle(circleShape, boundsXY.xy()))
  {
    vertices.emplace_back(v.x(), v.y(), boundsXY.min.z());
    vertices.emplace_back(v.x(), v.y(), boundsXY.max.z());
  }
  return vertices;
}

auto makeVerticesForWedges(
  const std::vector<vm::vec2d>& outerCircle, const vm::bbox2d& bounds)
{
  // The bounds are too small to create an inner circle, but we can still create
  // wedges for the hollow cylinder.
  // Generate four points (here called corners) where the wedges should meet.
  // If the bounds are square, all corners coincide. If the bounds are
  // rectangular, two pairs of corners coincide.
  // Then map each vertex of the outer circle to the closest corner.
  const auto offset = vm::min(bounds.size().x(), bounds.size().y()) / 2.0;
  const auto corners = std::vector<vm::vec2d>{
    {bounds.min.x() + offset, bounds.min.y() + offset},
    {bounds.min.x() + offset, bounds.max.y() - offset},
    {bounds.max.x() - offset, bounds.min.y() + offset},
    {bounds.max.x() - offset, bounds.max.y() - offset},
  };
  return outerCircle | std::views::transform([&](const auto& v) {
           return *std::ranges::min_element(corners, [&](const auto& a, const auto& b) {
             return vm::squared_distance(v, a) < vm::squared_distance(v, b);
           });
         })
         | kdl::ranges::to<std::vector>();
}

auto makeHollowCylinderInnerCircle(
  const std::vector<vm::vec2d>& outerCircle,
  const double thickness,
  const CircleShape& circleShape,
  const vm::bbox2d& bounds)
{
  if (bounds.size().x() <= thickness * 2.0 || bounds.size().y() <= thickness * 2.0)
  {
    return Result<std::vector<vm::vec2d>>{makeVerticesForWedges(outerCircle, bounds)};
  }

  return std::visit(
    kdl::overload(
      [&](const ScalableCircle& scalable) -> Result<std::vector<vm::vec2d>> {
        const auto delta = vm::vec2d{thickness, thickness};
        const auto innerBounds = vm::bbox2d{bounds.min + delta, bounds.max - delta};
        return makeScalableCircle(scalable.precision, innerBounds);
      },
      [&](const auto& axisOrVertexAligned) -> Result<std::vector<vm::vec2d>> {
        const auto numSides = axisOrVertexAligned.numSides;
        auto outerLines = std::vector<vm::line2d>{};
        outerLines.reserve(numSides);
        for (size_t i = 0; i < numSides; ++i)
        {
          const auto p1 = outerCircle[i];
          const auto p2 = outerCircle[(i + 1) % numSides];
          outerLines.emplace_back(p1, vm::normalize(p2 - p1));
        }

        const auto innerLines =
          outerLines | std::views::transform([&](const auto& l) {
            const auto offsetDir = vm::vec2d{-l.direction.y(), l.direction.x()};
            return vm::line2d{l.point + offsetDir * thickness, l.direction};
          })
          | kdl::ranges::to<std::vector>();

        auto innerCircle = std::vector<vm::vec2d>{};
        innerCircle.reserve(numSides);
        for (size_t i = 0; i < numSides; ++i)
        {
          const auto l1 = innerLines[(i + numSides - 1) % numSides];
          const auto l2 = innerLines[i];
          const auto d = vm::intersect_line_line(l1, l2);
          if (!d)
          {
            return Error{"Failed to intersect lines"};
          }

          innerCircle.push_back(vm::point_at_distance(l1, *d));
        }

        return innerCircle;
      }),
    circleShape);
}

auto makeHollowCylinderFragmentVertices(
  const std::vector<vm::vec2d>& outerCircle,
  const std::vector<vm::vec2d>& innerCircle,
  const size_t i,
  const vm::bbox3d& boundsXY)
{
  contract_pre(outerCircle.size() == innerCircle.size());

  const auto numSides = outerCircle.size();

  const auto po = outerCircle[(i + 0) % numSides];
  const auto pi = innerCircle[(i + 0) % numSides];
  const auto no = outerCircle[(i + 1) % numSides];
  const auto ni = innerCircle[(i + 1) % numSides];

  const auto brushVertices = std::vector<vm::vec3d>{
    {po, boundsXY.min.z()},
    {po, boundsXY.max.z()},
    {pi, boundsXY.min.z()},
    {pi, boundsXY.max.z()},
    {no, boundsXY.min.z()},
    {no, boundsXY.max.z()},
    {ni, boundsXY.min.z()},
    {ni, boundsXY.max.z()},
  };

  return brushVertices;
}

// Maps the tunnel (extrusion) axis to the span and vertical axes of the arch's
// cross-section. Arches rise along world Z where possible so they stand upright.
struct ArchAxes
{
  size_t tunnel;
  size_t span;
  size_t vertical;
};

ArchAxes archAxes(const vm::axis::type axis)
{
  switch (axis)
  {
  case vm::axis::x:
    return {vm::axis::x, vm::axis::y, vm::axis::z};
  case vm::axis::y:
    return {vm::axis::y, vm::axis::x, vm::axis::z};
  default: // vm::axis::z
    return {vm::axis::z, vm::axis::x, vm::axis::y};
  }
}

// Interpolates the point on segment a->b at vertical coordinate v.
vm::vec2d crossingAtV(const vm::vec2d& a, const vm::vec2d& b, const double v)
{
  const auto t = (v - a.y()) / (b.y() - a.y());
  return vm::vec2d{a.x() + (b.x() - a.x()) * t, v};
}

// Returns the normal of segment a->b that points away from the given center.
vm::vec2d outwardNormal(const vm::vec2d& a, const vm::vec2d& b, const vm::vec2d& center)
{
  const auto d = b - a;
  const auto normal = vm::vec2d{-d.y(), d.x()};
  return vm::dot(normal, (a + b) / 2.0 - center) < 0.0 ? -normal : normal;
}

// Indices of the contiguous run of circle vertices at or above the springing line.
std::vector<size_t> archUpperRun(const std::vector<vm::vec2d>& circle, const double vMin)
{
  const auto n = circle.size();
  const auto isUpper = [&](const size_t i) { return circle[i].y() >= vMin; };

  // Start of the contiguous upper run: an upper vertex whose predecessor is below.
  const auto firstUpper = kdl::index_of(std::views::iota(0u, n), [&](const auto i) {
    return isUpper(i) && !isUpper((i + n - 1) % n);
  });

  if (!firstUpper)
  {
    return {};
  }

  return std::views::iota(0u, n)
         | std::views::transform([&](const auto i) { return (*firstUpper + i) % n; })
         | std::views::take_while(isUpper) | kdl::ranges::to<std::vector>();
}

// Walks the given run along the given circle, capping both ends with a foot on the
// springing line so that the arch sits flat.
std::vector<vm::vec2d> archBoundary(
  const std::vector<vm::vec2d>& circle,
  const std::vector<size_t>& upper,
  const double vMin)
{
  const auto n = circle.size();
  const auto first = upper.front();
  const auto last = upper.back();
  const auto beforeFirst = (first + n - 1) % n;
  const auto afterLast = (last + 1) % n;

  auto boundary = std::vector<vm::vec2d>{};
  boundary.reserve(upper.size() + 2);
  boundary.push_back(crossingAtV(circle[beforeFirst], circle[first], vMin));
  for (const auto i : upper)
  {
    boundary.emplace_back(circle[i].x(), std::max(circle[i].y(), vMin));
  }
  boundary.push_back(crossingAtV(circle[last], circle[afterLast], vMin));
  return boundary;
}

// The cross-section an arch is built from: the axes it is laid out on, the circle its
// band follows and the boundary of its outside, running from one foot to the other.
struct ArchCrossSection
{
  ArchAxes axes;
  vm::bbox2d circleBounds;
  std::vector<vm::vec2d> circle;
  std::vector<size_t> upper;
  std::vector<vm::vec2d> outerBoundary;
};

std::optional<ArchCrossSection> makeArchCrossSection(
  const vm::bbox3d& bounds, const CircleShape& circleShape, const vm::axis::type axis)
{
  const auto axes = archAxes(axis);

  const auto sMin = bounds.min[axes.span];
  const auto sMax = bounds.max[axes.span];
  const auto vMin = bounds.min[axes.vertical];
  const auto vMax = bounds.max[axes.vertical];
  const auto height = vMax - vMin;
  const auto span = sMax - sMin;

  // The bounds are often degenerate mid-drag; emit no brushes rather than erroring.
  if (height <= 0.0 || span <= 0.0)
  {
    return std::nullopt;
  }

  // Upper half of an ellipse whose diameter lies on the springing line (v == vMin). Build
  // the full ellipse in a bounds doubled downwards, then keep only the upper half,
  // reusing the cylinder circle-mode machinery.
  const auto circleBounds = vm::bbox2d{{sMin, vMin - height}, {sMax, vMax}};

  auto circle = makeCircle(circleShape, circleBounds);
  auto upper = archUpperRun(circle, vMin);
  if (upper.empty())
  {
    return std::nullopt;
  }

  auto outerBoundary = archBoundary(circle, upper, vMin);
  return ArchCrossSection{
    axes, circleBounds, std::move(circle), std::move(upper), std::move(outerBoundary)};
}

vm::vec3d archPoint(const ArchAxes& axes, const vm::vec2d& p, const double w)
{
  auto result = vm::vec3d{};
  result[axes.span] = p.x();
  result[axes.vertical] = p.y();
  result[axes.tunnel] = w;
  return result;
}

/**
 * The height of a roof at every bend of its slopes, as a fraction of its total height, by
 * the fraction of the way from its eaves to its top.
 */
std::vector<vm::vec2d> roofProfile(const RoofType type)
{
  switch (type)
  {
  case RoofType::Gable:
  case RoofType::Hip:
  case RoofType::Shed:
    return {{0, 0}, {1, 1}};
  case RoofType::Gambrel:
    return {{0, 0}, {0.5, 0.75}, {1, 1}};
  case RoofType::Mansard:
    return {{0, 0}, {0.25, 0.75}, {1, 1}};
  case RoofType::Barrel:
  case RoofType::Dome:
    return std::views::iota(0, 9) | std::views::transform([](const auto i) {
             const auto angle = double(i) * vm::Cd::half_pi() / 8.0;
             return vm::vec2d{1.0 - std::cos(angle), std::sin(angle)};
           })
           | kdl::ranges::to<std::vector>();
  case RoofType::Flat:
    return {{0, 0}, {1, 0}};
  }
  return {};
}

/** Whether the wall with the given index is one of the given walls. */
bool isFixed(const std::vector<bool>& fixedWalls, const size_t i)
{
  return i < fixedWalls.size() && fixedWalls[i];
}

/**
 * Moves every wall of a floor plan outward by the given distance, or inward if it is
 * negative, except for the fixed walls. Fails if a wall would shrink to nothing or turn
 * around because the floor plan is too narrow.
 */
Result<std::vector<std::vector<vm::vec2d>>> moveWalls(
  const std::vector<std::vector<vm::vec2d>>& loops,
  const double distance,
  const std::vector<bool>& fixedWalls = {})
{
  auto result = std::vector<std::vector<vm::vec2d>>{};
  auto i = size_t(0);
  for (const auto& loop : loops)
  {
    const auto n = loop.size();
    const auto outward = [&](const size_t k) {
      const auto direction = vm::normalize(loop[(k + 1) % n] - loop[k]);
      return vm::vec2d{direction.y(), -direction.x()};
    };
    const auto distanceOf = [&](const size_t k) {
      return isFixed(fixedWalls, i + k) ? 0.0 : distance;
    };

    // every corner moves to where the walls before and after it meet
    auto moved = std::vector<vm::vec2d>{};
    for (size_t k = 0; k < n; ++k)
    {
      const auto a = outward((k + n - 1) % n);
      const auto b = outward(k);
      const auto da = distanceOf((k + n - 1) % n);
      const auto db = distanceOf(k);
      const auto det = a.x() * b.y() - a.y() * b.x();
      moved.push_back(
        loop[k] + vm::vec2d{da * b.y() - db * a.y(), db * a.x() - da * b.x()} / det);
    }
    for (size_t k = 0; k < n; ++k)
    {
      if (
        vm::dot(moved[(k + 1) % n] - moved[k], loop[(k + 1) % n] - loop[k])
        <= vm::Cd::almost_zero())
      {
        return Error{"The floor plan is too narrow for the overhang or the rim"};
      }
    }
    result.push_back(std::move(moved));
    i += n;
  }
  return result;
}

/**
 * Returns how fast every wall of a floor plan moves inward. The walls that a roof doesn't
 * rise from don't move and become gables. A shed roof rises from the walls that face the
 * direction, and a gable roof has a gable at the end of every wing. Without a direction,
 * a roof rises at right angles to the longest wall, so that it follows a turned building,
 * and only wings that are longer than they are wide end in a gable.
 */
std::vector<double> roofWallSpeeds(
  const RoofType type,
  const std::vector<std::vector<vm::vec2d>>& loops,
  const std::optional<vm::vec3d>& direction)
{
  contract_pre(!direction || direction->z() == 0.0);

  auto walls = std::vector<vm::vec2d>{};
  for (const auto& loop : loops)
  {
    for (size_t i = 0; i < loop.size(); ++i)
    {
      walls.push_back(loop[(i + 1) % loop.size()] - loop[i]);
    }
  }
  const auto longest = std::ranges::max(
    walls | std::views::transform([](const auto& w) { return vm::length(w); }));

  // either way works, so rise towards +Y, or towards +X if the wall runs along Y; of
  // equally long walls, the one that rises most towards +Y and then +X wins, so that it
  // doesn't matter where a loop starts
  auto rise = vm::vec2d{0, 0};
  for (const auto& wall : walls)
  {
    if (vm::length(wall) > longest - 1e-6)
    {
      auto r = vm::normalize(vm::vec2d{-wall.y(), wall.x()});
      r = r.y() < -1e-9 || (r.y() < 1e-9 && r.x() < 0.0) ? -r : r;
      if (r.y() > rise.y() + 1e-9 || (r.y() > rise.y() - 1e-9 && r.x() > rise.x()))
      {
        rise = r;
      }
    }
  }
  rise = direction ? direction->xy() : rise;

  auto result = std::vector<double>{};
  for (const auto& loop : loops)
  {
    for (size_t i = 0; i < loop.size(); ++i)
    {
      const auto& start = loop[i];
      const auto& end = loop[(i + 1) % loop.size()];
      const auto before = start - loop[(i + loop.size() - 1) % loop.size()];
      const auto wall = end - start;
      const auto after = loop[(i + 2) % loop.size()] - end;
      const auto inward = vm::normalize(vm::vec2d{-wall.y(), wall.x()});
      const auto across = std::abs(vm::dot(inward, rise)) < 0.5;

      // the outline turns around at the end of a wing
      const auto isWingEnd =
        vm::dot(vm::normalize(before), vm::normalize(after)) < -1.0 + 1e-6
        && before.x() * wall.y() - before.y() * wall.x() > 0.0;
      const auto narrowness =
        std::min(vm::length(before), vm::length(after)) - vm::length(wall);

      auto isGable = false;
      if (type == RoofType::Shed)
      {
        isGable = vm::dot(inward, rise) <= 0.5;
      }
      else if (!risesFromAllSides(type))
      {
        isGable =
          isWingEnd
          && (direction ? across : narrowness > 1e-6 || (narrowness > -1e-6 && across));
      }
      result.push_back(isGable ? 0.0 : 1.0);
    }
  }
  return result;
}

/** The time at which the last band ends. */
double roofTop(const std::vector<RoofBand>& bands)
{
  auto result = 0.0;
  for (const auto& band : bands)
  {
    result = std::max(result, band.corners[2].z());
  }
  return result;
}

/**
 * Cuts the bands of a roof where its profile bends, so that every part is flat, and lifts
 * the parts to the height of the profile above the given bottom.
 */
std::vector<std::vector<vm::vec3d>> makeRoofSlopes(
  const std::vector<RoofBand>& bands,
  const std::vector<vm::vec2d>& profile,
  const double top,
  const double bottom,
  const double height)
{
  auto result = std::vector<std::vector<vm::vec3d>>{};
  for (const auto& band : bands)
  {
    const auto& c = band.corners;
    for (size_t i = 0; i + 1 < profile.size(); ++i)
    {
      const auto& [from, to] = std::tuple{profile[i], profile[i + 1]};
      const auto start = std::max(c[0].z(), from.x() * top);
      const auto end = std::min(c[2].z(), to.x() * top);
      if (start < end)
      {
        // the point at time t on the side of the band from p to q
        const auto lift = [&](const auto& p, const auto& q, const double t) {
          const auto point =
            vm::mix(p, q, vm::vec3d::fill((t - p.z()) / (q.z() - p.z())));
          const auto z =
            vm::mix(from.y(), to.y(), (t / top - from.x()) / (to.x() - from.x()));
          return vm::vec3d{point.xy(), bottom + height * z};
        };
        result.push_back(
          {lift(c[0], c[3], start),
           lift(c[1], c[2], start),
           lift(c[1], c[2], end),
           lift(c[0], c[3], end)});
      }
    }
  }
  return result;
}

/**
 * Returns the space between the given height and a slope of a roof, after lowering the
 * slope by the given depth.
 */
Polyhedron3 makeSpaceBelow(
  const std::vector<vm::vec3d>& slope, const double z, const double depth)
{
  auto points = std::vector<vm::vec3d>{};
  for (const auto& point : slope)
  {
    points.push_back(point - vm::vec3d{0, 0, depth});
    points.push_back(vm::vec3d{point.xy(), z});
  }
  return Polyhedron3{std::move(points)};
}

/**
 * Merges the parts of a roof over a convex floor plan into one, so that the roof consists
 * of fewer brushes. That is possible because every profile gets flatter towards the top.
 */
std::vector<Polyhedron3> mergeIfConvex(
  std::vector<Polyhedron3> parts, const bool isConvex)
{
  if (!isConvex || parts.size() < 2)
  {
    return parts;
  }
  auto points = std::vector<vm::vec3d>{};
  for (const auto& part : parts)
  {
    const auto positions = part.vertexPositions();
    points.insert(points.end(), positions.begin(), positions.end());
  }
  return {Polyhedron3{std::move(points)}};
}

/** Returns the slopes of a hollow roof with the given vertical thickness. */
std::vector<Polyhedron3> makeSlabs(
  const std::vector<std::vector<vm::vec3d>>& slopes, const double thickness)
{
  auto result = std::vector<Polyhedron3>{};
  for (const auto& slope : slopes)
  {
    auto points = slope;
    for (const auto& point : slope)
    {
      points.push_back(point - vm::vec3d{0, 0, thickness});
    }
    result.emplace_back(std::move(points));
  }
  return result;
}

/**
 * Returns the walls that close the gables of a hollow roof with the given vertical
 * thickness, on the walls of the building, between the given height and the given
 * slopes. A gable is a wall of the floor plan that doesn't move, and a fixed wall needs
 * none because it stands against a higher part of the building.
 */
std::vector<Polyhedron3> makeGableWalls(
  const std::vector<std::vector<vm::vec2d>>& loops,
  const std::vector<double>& speeds,
  const std::vector<bool>& fixedWalls,
  const std::vector<std::vector<vm::vec3d>>& slopes,
  const double z,
  const double thickness,
  const bool isConvex)
{
  auto result = std::vector<Polyhedron3>{};

  // the walls below the gables end at the bisectors of their corners, so that they
  // neither overlap nor leave gaps where they meet
  auto i = size_t(0);
  for (const auto& loop : loops)
  {
    const auto direction = [&](const size_t k) {
      return vm::normalize(loop[(k + 1) % loop.size()] - loop[k % loop.size()]);
    };
    for (size_t k = 0; k < loop.size(); ++k, ++i)
    {
      if (speeds[i] != 0.0 || isFixed(fixedWalls, i))
      {
        continue;
      }

      const auto start = vm::vec3d{loop[k], z};
      const auto end = vm::vec3d{loop[(k + 1) % loop.size()], z};
      const auto inward = vm::vec3d{-direction(k).y(), direction(k).x(), 0};
      const auto startBisector = direction(k + loop.size() - 1) + direction(k);
      const auto endBisector = direction(k) + direction(k + 1);
      const auto planes = std::array{
        vm::plane3d{start, -inward},
        vm::plane3d{start + inward * thickness, inward},
        vm::plane3d{start, -vm::normalize(vm::vec3d{startBisector, 0})},
        vm::plane3d{end, vm::normalize(vm::vec3d{endBisector, 0})}};

      auto parts = std::vector<Polyhedron3>{};
      for (const auto& slope : slopes)
      {
        // rounding errors can leave a sliver of a slope with no space below it
        auto part = makeSpaceBelow(slope, z, thickness);
        if (part.polyhedron() && std::ranges::none_of(planes, [&](const auto& plane) {
              return part.clip(plane).empty();
            }))
        {
          parts.push_back(std::move(part));
        }
      }
      for (auto& part : mergeIfConvex(std::move(parts), isConvex))
      {
        result.push_back(std::move(part));
      }
    }
  }
  return result;
}

/**
 * Returns a rim of the given thickness around the edge of a floor plan, except along the
 * fixed walls, between the given heights. Its pieces meet at the bisectors of the
 * corners.
 */
Result<std::vector<Polyhedron3>> makeRim(
  const std::vector<std::vector<vm::vec2d>>& loops,
  const std::vector<bool>& fixedWalls,
  const double thickness,
  const double bottom,
  const double top)
{
  return moveWalls(loops, -thickness, fixedWalls)
         | kdl::transform([&](const auto& insides) {
             auto result = std::vector<Polyhedron3>{};
             auto i = size_t(0);
             for (size_t l = 0; l < loops.size(); ++l)
             {
               const auto& [loop, inside] = std::tie(loops[l], insides[l]);
               for (size_t k = 0; k < loop.size(); ++k, ++i)
               {
                 if (isFixed(fixedWalls, i))
                 {
                   continue;
                 }
                 const auto next = (k + 1) % loop.size();
                 auto points = std::vector<vm::vec3d>{};
                 for (const auto& point : {loop[k], loop[next], inside[next], inside[k]})
                 {
                   points.emplace_back(point, bottom);
                   points.emplace_back(point, top);
                 }
                 result.emplace_back(std::move(points));
               }
             }
             return result;
           });
}

/**
 * Turns the material of the sloped faces so that it runs down the slope, and moves it so
 * that a row of roof tiles starts at the bottom of every slope. Otherwise, roof tiles
 * would be sideways or upside down on some sides.
 */
Result<Brush> alignMaterialToSlopes(Brush brush)
{
  for (auto& face : brush.faces())
  {
    const auto& normal = face.normal();
    if (normal.z() == 0.0 || std::abs(normal.z()) == 1.0)
    {
      continue;
    }

    const auto bottom = std::ranges::min(
      face.vertexPositions(), {}, [](const auto& position) { return position.z(); });

    // turn the material so that one of its axes runs along the eaves, as the UV rotate
    // tool does when it snaps to an edge
    const auto toFace = face.toUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});
    const auto eaves = bottom + vm::cross(normal, vm::vec3d{0, 0, 1});
    auto uvAttributes = face.uvAttributes();
    uvAttributes.rotation =
      face.measureUvAngle(vm::vec2f{toFace * bottom}, vm::vec2f{toFace * eaves});
    if (const auto result = face.setUvAttributes(uvAttributes); result.is_error())
    {
      return Error{"Cannot align material to slope"};
    }

    // a quarter turn keeps that, so one of the four turns runs down the slope
    const auto down = normal * normal.z() - vm::vec3d{0, 0, 1};
    for (size_t i = 0; i < 3 && vm::dot(face.vAxis(), down) < 0.5 * vm::length(down); ++i)
    {
      if (const auto result = face.rotateUv(90.0f); result.is_error())
      {
        return Error{"Cannot align material to slope"};
      }
    }

    uvAttributes = face.uvAttributes();
    uvAttributes.offset[1] -= face.uvCoords(bottom).y() * face.textureSize().y();
    if (const auto result = face.setUvAttributes(uvAttributes); result.is_error())
    {
      return Error{"Cannot align material to slope"};
    }
  }
  return brush;
}

/** Whether the floor plan is a single loop that only turns left. */
bool isConvex(const std::vector<std::vector<vm::vec2d>>& loops)
{
  if (loops.size() != 1)
  {
    return false;
  }
  const auto& loop = loops.front();
  return std::ranges::all_of(std::views::iota(size_t(0), loop.size()), [&](const auto i) {
    const auto before = loop[i] - loop[(i + loop.size() - 1) % loop.size()];
    const auto after = loop[(i + 1) % loop.size()] - loop[i];
    return before.x() * after.y() - before.y() * after.x() >= 0.0;
  });
}

/** Gives the upright faces of a brush the given material. */
Brush paintUprightFaces(Brush brush, const std::string& materialName)
{
  for (auto& face : brush.faces())
  {
    if (std::abs(face.normal().z()) < 1e-6)
    {
      face.setMaterialName(materialName);
    }
  }
  return brush;
}

/**
 * Creates a roof whose eaves run along a floor plan, the walls of the building moved
 * outward by the overhang except for the fixed walls, and that rises from the walls that
 * move. The given function returns the bottom of the roof and how much higher its top is,
 * by how far the top is from the eaves and by how much of that height the roof rises from
 * the eaves to the walls.
 */
Result<std::vector<Brush>> createRoofOnFloorPlan(
  const BrushBuilder& builder,
  const std::vector<std::vector<vm::vec2d>>& loops,
  const std::vector<std::vector<vm::vec2d>>& walls,
  const std::vector<double>& speeds,
  const std::vector<bool>& fixedWalls,
  const RoofShape& shape,
  const std::function<std::array<double, 2>(double, double)>& heights,
  const std::string& materialName,
  const std::string& wallMaterialName)
{
  return computeRoofBands(loops, speeds) | kdl::and_then([&](const auto& bands) {
           // the roof above the walls keeps its profile, and the eaves, this fraction of
           // the way to the top, continue it at its pitch
           const auto top = roofTop(bands);
           const auto out = top > 0.0 ? std::min(shape.overhang / top, 1.0) : 0.0;
           auto profile = roofProfile(shape.type);
           const auto rise = out * profile.back().y();
           for (auto& point : profile)
           {
             point = vm::vec2d{out, rise} + point * (1.0 - out);
           }
           profile.insert(profile.begin(), vm::vec2d{0, 0});
           profile.erase(
             std::ranges::unique(profile, {}, [](const auto& p) { return p.x(); })
               .begin(),
             profile.end());
           const auto [bottom, height] = heights(top, rise);
           const auto wallTop = bottom + height * rise;

           // a flat roof is a slab, or a block without a thickness
           const auto isFlat = shape.type == RoofType::Flat;
           const auto eave = shape.thickness.value_or(isFlat ? height : 0.0);
           const auto slopes = makeRoofSlopes(bands, profile, top, bottom + eave, height);
           const auto hangsOver = [&](const auto& slope) {
             return !isFlat && std::ranges::all_of(slope, [&](const auto& point) {
               return point.z() <= wallTop + eave + 1e-6;
             });
           };
           const auto overWalls = slopes | std::views::filter(std::not_fn(hangsOver))
                                  | kdl::ranges::to<std::vector>();
           const auto convex = isConvex(loops);

           auto roof = std::vector<Polyhedron3>{};
           auto gableWalls = std::vector<Polyhedron3>{};
           if (shape.thickness && !isFlat)
           {
             roof = makeSlabs(slopes, *shape.thickness);
             gableWalls = makeGableWalls(
               walls, speeds, fixedWalls, overWalls, wallTop, *shape.thickness, convex);
           }
           else
           {
             roof = mergeIfConvex(
               overWalls | std::views::transform([&](const auto& slope) {
                 return makeSpaceBelow(slope, wallTop, 0.0);
               }) | kdl::ranges::to<std::vector>(),
               convex);
             for (const auto& slope : slopes | std::views::filter(hangsOver))
             {
               roof.push_back(makeSpaceBelow(slope, bottom, 0.0));
             }
           }

           auto rim = isFlat && shape.thickness && height > 0.0
                        ? makeRim(
                            loops,
                            fixedWalls,
                            *shape.thickness,
                            bottom + eave,
                            bottom + eave + height)
                        : Result<std::vector<Polyhedron3>>{std::vector<Polyhedron3>{}};
           return std::move(rim) | kdl::and_then([&](auto rimParts) {
                    gableWalls.insert(gableWalls.end(), rimParts.begin(), rimParts.end());

                    // the upright faces of a solid roof, such as its gable ends, are
                    // walls, too
                    const auto toBrushes = [&](
                                             const auto& parts,
                                             const std::string& material,
                                             const std::string& uprightMaterial) {
                      // Skip parts that are degenerate mid-drag
                      return parts | std::views::filter([](const auto& p) {
                               return p.polyhedron();
                             })
                             | std::views::transform([&](const auto& polyhedron) {
                                 return builder.createBrush(polyhedron, material)
                                        | kdl::and_then(alignMaterialToSlopes)
                                        | kdl::transform([&](auto brush) {
                                            return paintUprightFaces(
                                              std::move(brush), uprightMaterial);
                                          });
                               });
                    };
                    const auto isSolid = !shape.thickness || isFlat;
                    return kdl::views::concat(
                             toBrushes(
                               roof,
                               materialName,
                               isSolid ? wallMaterialName : materialName),
                             toBrushes(gableWalls, wallMaterialName, wallMaterialName))
                           | kdl::fold;
                  });
         });
}

auto setZ(const std::vector<vm::vec2d>& vertices, const double z)
{
  return vertices | std::views::transform([&](const auto& v) { return vm::vec3d{v, z}; })
         | kdl::ranges::to<std::vector>();
}

/** If a scalable cone is stretched, it doesn't have one vertex as the tip. Instead,
 * the tip is an edge.
 */
auto makeScalableConeTip(const vm::bbox3d& boundsXY)
{
  const auto offset = vm::min(boundsXY.xy().size().x(), boundsXY.xy().size().y()) / 2.0;
  return kdl::vec_sort_and_remove_duplicates(std::vector<vm::vec2d>{
    {boundsXY.xy().min.x() + offset, boundsXY.xy().min.y() + offset},
    {boundsXY.xy().min.x() + offset, boundsXY.xy().max.y() - offset},
    {boundsXY.xy().max.x() - offset, boundsXY.xy().min.y() + offset},
    {boundsXY.xy().max.x() - offset, boundsXY.xy().max.y() - offset},
  });
}

auto makeCone(const CircleShape& circleShape, const vm::bbox3d& boundsXY)
{
  return std::visit(
    kdl::overload(
      [&](const ScalableCircle& scalableCircle) {
        return kdl::views::concat(
                 setZ(
                   makeScalableCircle(scalableCircle.precision, boundsXY.xy()),
                   boundsXY.min.z()),
                 setZ(makeScalableConeTip(boundsXY), boundsXY.max.z()))
               | kdl::ranges::to<std::vector>();
      },
      [&](const auto&) {
        return kdl::vec_push_back(
          setZ(makeCircle(circleShape, boundsXY.xy()), boundsXY.min.z()),
          vm::vec3d{boundsXY.xy().center(), boundsXY.max.z()});
      }),
    circleShape);
}

auto subDivideRatios(const std::vector<double>& ratios)
{
  auto newRatios = std::vector<double>{};
  newRatios.push_back(ratios.front());
  for (size_t j = 1; j < ratios.size(); ++j)
  {
    const auto previousSize = ratios[j - 1];
    const auto currentSize = ratios[j];
    newRatios.push_back((previousSize + currentSize) / 2.0);
  }
  newRatios.push_back(ratios.back());
  return newRatios;
}

auto makeSizeRatiosPerRing(const size_t precision)
{
  auto sizeRatios = std::vector<double>{0.0, 1.0 / 2.0, 7.0 / 8.0, 1.0};
  for (size_t i = 0; i < precision; ++i)
  {
    sizeRatios = subDivideRatios(sizeRatios);
  }

  const auto n = sizeRatios.size();
  for (size_t i = 0; i < n - 1; ++i)
  {
    sizeRatios.push_back(sizeRatios[n - i - 2]);
  }

  return sizeRatios;
}

auto makeZRatiosPerRing(const size_t precision)
{
  auto zRatios = std::vector<double>{1.0, 7.0 / 8.0, 1.0 / 2.0, 0.0};
  for (size_t i = 0; i < precision; ++i)
  {
    zRatios = subDivideRatios(zRatios);
  }

  const auto n = zRatios.size();
  for (size_t i = 0; i < n - 1; ++i)
  {
    zRatios.push_back(-zRatios[n - i - 2]);
  }

  return zRatios;
}

auto makeScalableUvSphere(const vm::bbox3d& boundsXY, const size_t precision)
{
  const auto zRatios = makeZRatiosPerRing(precision);
  const auto getZ = [&](const size_t i) {
    const auto center = boundsXY.center();
    const auto size = boundsXY.size() / 2.0;
    return center.z() + size.z() * zRatios[i];
  };

  const auto sizeRatios = makeSizeRatiosPerRing(precision);
  const auto getBounds = [&](const size_t i) {
    const auto s = vm::min(boundsXY.size().x(), boundsXY.size().y()) / 2.0;
    return boundsXY.xy().expand(-s * (1 - sizeRatios[i]));
  };

  const auto numRings = size_t(std::pow(2, precision)) * 12 / 2 - 1;

  auto vertices = std::vector<vm::vec3d>{};
  kdl::vec_append(vertices, setZ(makeScalableConeTip(boundsXY), getZ(0)));
  for (size_t i = 1; i <= numRings; ++i)
  {
    kdl::vec_append(vertices, setZ(makeScalableCircle(precision, getBounds(i)), getZ(i)));
  }
  kdl::vec_append(vertices, setZ(makeScalableConeTip(boundsXY), getZ(numRings + 1)));

  return vertices;
}

auto makeRing(
  const double angle, const CircleShape& circleShape, const vm::bbox3d& boundsXY)
{
  const auto r = std::sin(angle);
  const auto z = boundsXY.center().z() + std::cos(angle) * boundsXY.size().z() / 2.0;
  const auto t = vm::translation_matrix(boundsXY.xy().center())
                 * vm::scaling_matrix(vm::vec2d{r, r})
                 * vm::translation_matrix(-boundsXY.xy().center());
  const auto circle = t * makeCircle(circleShape, boundsXY.xy());
  return circle | std::views::transform([&](const auto& v) { return vm::vec3d{v, z}; })
         | kdl::ranges::to<std::vector>();
}

auto makeAlignedUvSphere(
  const vm::bbox3d& boundsXY, const CircleShape& circleShape, const size_t numRings)
{
  const auto angleDelta = vm::Cd::pi() / (double(numRings) + 1.0);

  auto vertices = std::vector<vm::vec3d>{};
  vertices.emplace_back(boundsXY.xy().center(), boundsXY.max.z());

  for (size_t i = 0; i < numRings; ++i)
  {
    kdl::vec_append(vertices, makeRing(double(i) * angleDelta, circleShape, boundsXY));
  }

  vertices.emplace_back(boundsXY.xy().center(), boundsXY.min.z());

  // ensure that the sphere fills the bounds when number of rings is equal
  const auto centerRingRadius = std::sin(angleDelta * double(numRings / 2));
  const auto extraScale = numRings % 2 == 0 ? 1.0 / centerRingRadius : 1.0;
  const auto transform = vm::translation_matrix(boundsXY.center())
                         * vm::scaling_matrix(vm::vec3d{extraScale, extraScale, 1.0})
                         * vm::translation_matrix(-boundsXY.center());

  return transform * vertices;
}

} // namespace

BrushBuilder::BrushBuilder(const MapFormat mapFormat, const vm::bbox3d& worldBounds)
  : m_mapFormat{mapFormat}
  , m_worldBounds{worldBounds}
  , m_defaultUvAttributes{}
  , m_defaultSurfaceAttributes{}
{
}

BrushBuilder::BrushBuilder(
  const MapFormat mapFormat,
  const vm::bbox3d& worldBounds,
  UvAttributes defaultUvAttributes,
  SurfaceAttributes defaultSurfaceAttributes)
  : m_mapFormat{mapFormat}
  , m_worldBounds{worldBounds}
  , m_defaultUvAttributes{std::move(defaultUvAttributes)}
  , m_defaultSurfaceAttributes{std::move(defaultSurfaceAttributes)}
{
}

Result<Brush> BrushBuilder::createCube(
  const double size, const std::string& materialName) const
{
  return createCuboid(
    vm::bbox3d{size / 2.0},
    materialName,
    materialName,
    materialName,
    materialName,
    materialName,
    materialName);
}

Result<Brush> BrushBuilder::createCube(
  double size,
  const std::string& leftMaterial,
  const std::string& rightMaterial,
  const std::string& frontMaterial,
  const std::string& backMaterial,
  const std::string& topMaterial,
  const std::string& bottomMaterial) const
{
  return createCuboid(
    vm::bbox3d{size / 2.0},
    leftMaterial,
    rightMaterial,
    frontMaterial,
    backMaterial,
    topMaterial,
    bottomMaterial);
}

Result<Brush> BrushBuilder::createCuboid(
  const vm::vec3d& size, const std::string& materialName) const
{
  return createCuboid(
    vm::bbox3d{-size / 2.0, size / 2.0},
    materialName,
    materialName,
    materialName,
    materialName,
    materialName,
    materialName);
}

Result<Brush> BrushBuilder::createCuboid(
  const vm::vec3d& size,
  const std::string& leftMaterial,
  const std::string& rightMaterial,
  const std::string& frontMaterial,
  const std::string& backMaterial,
  const std::string& topMaterial,
  const std::string& bottomMaterial) const
{
  return createCuboid(
    vm::bbox3d{-size / 2.0, size / 2.0},
    leftMaterial,
    rightMaterial,
    frontMaterial,
    backMaterial,
    topMaterial,
    bottomMaterial);
}

Result<Brush> BrushBuilder::createCuboid(
  const vm::bbox3d& bounds, const std::string& materialName) const
{
  return createCuboid(
    bounds,
    materialName,
    materialName,
    materialName,
    materialName,
    materialName,
    materialName);
}

Result<Brush> BrushBuilder::createCuboid(
  const vm::bbox3d& bounds,
  const std::string& leftMaterial,
  const std::string& rightMaterial,
  const std::string& frontMaterial,
  const std::string& backMaterial,
  const std::string& topMaterial,
  const std::string& bottomMaterial) const
{
  return std::vector{
           BrushFace::create(
             bounds.min,
             bounds.min + vm::vec3d{0, 1, 0},
             bounds.min + vm::vec3d{0, 0, 1},
             leftMaterial,
             m_defaultUvAttributes,
             m_defaultSurfaceAttributes,
             m_mapFormat), // left
           BrushFace::create(
             bounds.max,
             bounds.max + vm::vec3d{0, 0, 1},
             bounds.max + vm::vec3d{0, 1, 0},
             rightMaterial,
             m_defaultUvAttributes,
             m_defaultSurfaceAttributes,
             m_mapFormat), // right
           BrushFace::create(
             bounds.min,
             bounds.min + vm::vec3d{0, 0, 1},
             bounds.min + vm::vec3d{1, 0, 0},
             frontMaterial,
             m_defaultUvAttributes,
             m_defaultSurfaceAttributes,
             m_mapFormat), // front
           BrushFace::create(
             bounds.max,
             bounds.max + vm::vec3d{1, 0, 0},
             bounds.max + vm::vec3d{0, 0, 1},
             backMaterial,
             m_defaultUvAttributes,
             m_defaultSurfaceAttributes,
             m_mapFormat), // back
           BrushFace::create(
             bounds.max,
             bounds.max + vm::vec3d{0, 1, 0},
             bounds.max + vm::vec3d{1, 0, 0},
             topMaterial,
             m_defaultUvAttributes,
             m_defaultSurfaceAttributes,
             m_mapFormat), // top
           BrushFace::create(
             bounds.min,
             bounds.min + vm::vec3d{1, 0, 0},
             bounds.min + vm::vec3d{0, 1, 0},
             bottomMaterial,
             m_defaultUvAttributes,
             m_defaultSurfaceAttributes,
             m_mapFormat), // bottom
         }
         | kdl::fold | kdl::and_then([&](auto faces) {
             return Brush::create(m_worldBounds, std::move(faces));
           });
}

Result<Brush> BrushBuilder::createCylinder(
  const vm::bbox3d& bounds,
  const CircleShape& circleShape,
  const vm::axis::type axis,
  const std::string& textureName) const
{
  const auto toXY = vm::rotation_matrix(vm::vec3d::axis(axis), vm::vec3d{0, 0, 1});
  const auto fromXY = vm::rotation_matrix(vm::vec3d{0, 0, 1}, vm::vec3d::axis(axis));

  const auto cylinder = makeCylinder(circleShape, bounds.transform(toXY));
  return createBrush(fromXY * cylinder, textureName);
}

Result<std::vector<Brush>> BrushBuilder::createHollowCylinder(
  const vm::bbox3d& bounds,
  const double thickness,
  const CircleShape& circleShape,
  const vm::axis::type axis,
  const std::string& textureName) const
{
  const auto toXY = vm::rotation_matrix(vm::vec3d::axis(axis), vm::vec3d{0, 0, 1});
  const auto fromXY = vm::rotation_matrix(vm::vec3d{0, 0, 1}, vm::vec3d::axis(axis));
  const auto boundsXY = bounds.transform(toXY);

  const auto outerCircle = makeCircle(circleShape, boundsXY.xy());

  return makeHollowCylinderInnerCircle(outerCircle, thickness, circleShape, boundsXY.xy())
    .and_then([&](const auto& innerCircle) {
      contract_assert(innerCircle.size() == outerCircle.size());

      const auto numFragments = outerCircle.size();

      auto brushes = std::vector<Result<Brush>>{};
      brushes.reserve(numFragments);

      for (size_t i = 0; i < numFragments; ++i)
      {
        const auto fragmentVertices =
          makeHollowCylinderFragmentVertices(outerCircle, innerCircle, i, boundsXY);
        const auto rotatedFragmentVertices = fromXY * fragmentVertices;

        brushes.push_back(createBrush(rotatedFragmentVertices, textureName));
      }

      return brushes | kdl::fold;
    });
}

Result<std::vector<Brush>> BrushBuilder::createArch(
  const vm::bbox3d& bounds,
  const double thickness,
  const CircleShape& circleShape,
  const vm::axis::type axis,
  const std::string& textureName) const
{
  const auto section = makeArchCrossSection(bounds, circleShape, axis);
  if (!section)
  {
    return Result<std::vector<Brush>>{std::vector<Brush>{}};
  }

  const auto& axes = section->axes;
  const auto vMin = bounds.min[axes.vertical];
  const auto wMin = bounds.min[axes.tunnel];
  const auto wMax = bounds.max[axes.tunnel];

  return makeHollowCylinderInnerCircle(
           section->circle, thickness, circleShape, section->circleBounds)
         | kdl::and_then([&](const auto& inner) {
             contract_assert(inner.size() == section->circle.size());

             const auto& outerBoundary = section->outerBoundary;
             const auto innerBoundary = archBoundary(inner, section->upper, vMin);

             // Build each voussoir independently, skipping any that are degenerate
             // mid-drag.
             return std::views::iota(0u, outerBoundary.size() - 1)
                    | std::views::transform([&](const auto j) {
                        const auto& o0 = outerBoundary[j];
                        const auto& o1 = outerBoundary[j + 1];
                        const auto& i0 = innerBoundary[j];
                        const auto& i1 = innerBoundary[j + 1];

                        return Polyhedron3{
                          archPoint(axes, o0, wMin),
                          archPoint(axes, o0, wMax),
                          archPoint(axes, o1, wMin),
                          archPoint(axes, o1, wMax),
                          archPoint(axes, i0, wMin),
                          archPoint(axes, i0, wMax),
                          archPoint(axes, i1, wMin),
                          archPoint(axes, i1, wMax),
                        };
                      })
                    | std::views::filter([](const auto& p) { return p.polyhedron(); })
                    | std::views::transform([&](const auto& polyhedron) {
                        return createBrush(polyhedron, textureName);
                      })
                    | kdl::fold;
           });
}

Result<std::vector<Brush>> BrushBuilder::createSpandrelForArch(
  const vm::bbox3d& bounds,
  const double,
  const CircleShape& circleShape,
  const vm::axis::type axis,
  const std::string& textureName) const
{
  const auto section = makeArchCrossSection(bounds, circleShape, axis);
  if (!section)
  {
    return Result<std::vector<Brush>>{std::vector<Brush>{}};
  }

  const auto& axes = section->axes;
  const auto sMin = bounds.min[axes.span];
  const auto sMax = bounds.max[axes.span];
  const auto vMin = bounds.min[axes.vertical];
  const auto vMax = bounds.max[axes.vertical];
  const auto wMin = bounds.min[axes.tunnel];
  const auto wMax = bounds.max[axes.tunnel];

  const auto& outerBoundary = section->outerBoundary;
  const auto center = vm::vec2d{(sMin + sMax) / 2.0, vMin};

  // The outer boundary is convex and touches the top of the bounds, so fanning its
  // segments to the corner they face tiles the gap exactly. Segments that lie on the
  // bounds themselves fan into a degenerate brush and drop out.
  return std::views::iota(0u, outerBoundary.size() - 1)
         | std::views::transform([&](const auto j) {
             const auto& o0 = outerBoundary[j];
             const auto& o1 = outerBoundary[j + 1];
             const auto corner =
               vm::vec2d{outwardNormal(o0, o1, center).x() < 0.0 ? sMin : sMax, vMax};

             return Polyhedron3{
               archPoint(axes, o0, wMin),
               archPoint(axes, o0, wMax),
               archPoint(axes, o1, wMin),
               archPoint(axes, o1, wMax),
               archPoint(axes, corner, wMin),
               archPoint(axes, corner, wMax),
             };
           })
         | std::views::filter([](const auto& p) { return p.polyhedron(); })
         | std::views::transform(
           [&](const auto& polyhedron) { return createBrush(polyhedron, textureName); })
         | kdl::fold;
}

Result<Brush> BrushBuilder::createCone(
  const vm::bbox3d& bounds,
  const CircleShape& circleShape,
  const vm::axis::type axis,
  const std::string& textureName) const
{
  const auto toXY = vm::rotation_matrix(vm::vec3d::axis(axis), vm::vec3d{0, 0, 1});
  const auto fromXY = vm::rotation_matrix(vm::vec3d{0, 0, 1}, vm::vec3d::axis(axis));
  const auto boundsXY = bounds.transform(toXY);

  const auto cone = makeCone(circleShape, boundsXY);
  return createBrush(fromXY * cone, textureName);
}

Result<Brush> BrushBuilder::createUvSphere(
  const vm::bbox3d& bounds,
  const CircleShape& circleShape,
  const size_t numRings,
  const vm::axis::type axis,
  const std::string& textureName) const
{
  const auto fromXY = vm::rotation_matrix(vm::vec3d{0, 0, 1}, vm::vec3d::axis(axis));
  const auto toXY = vm::rotation_matrix(vm::vec3d::axis(axis), vm::vec3d{0, 0, 1});
  const auto boundsXY = bounds.transform(toXY);

  const auto sphere = std::visit(
    kdl::overload(
      [&](const ScalableCircle& scalable) {
        return makeScalableUvSphere(boundsXY, scalable.precision);
      },
      [&](const auto& edgeOrVertexAligned) {
        return makeAlignedUvSphere(boundsXY, edgeOrVertexAligned, numRings);
      }),
    circleShape);

  return createBrush(fromXY * sphere, textureName);
}

Result<Brush> BrushBuilder::createIcoSphere(
  const vm::bbox3d& bounds, const size_t iterations, const std::string& textureName) const
{
  const auto [sphereVertices_, sphereIndices] = sphereMesh<double>(iterations);

  return sphereIndices
         | std::views::transform(
           [sphereVertices = sphereVertices_, &textureName, this](const auto& face) {
             const auto& p1 = sphereVertices[face[0]];
             const auto& p2 = sphereVertices[face[1]];
             const auto& p3 = sphereVertices[face[2]];
             return BrushFace::create(
               p1,
               p2,
               p3,
               textureName,
               m_defaultUvAttributes,
               m_defaultSurfaceAttributes,
               m_mapFormat);
           })
         | kdl::fold | kdl::and_then([&](auto f) {
             return Brush::create(m_worldBounds, std::move(f));
           })
         | kdl::and_then([&](auto b) {
             const auto transform = vm::translation_matrix(bounds.min)
                                    * vm::scaling_matrix(bounds.size())
                                    * vm::scaling_matrix(vm::vec3d{0.5, 0.5, 0.5})
                                    * vm::translation_matrix(vm::vec3d{1, 1, 1});
             return b.transform(m_worldBounds, transform, false)
                    | kdl::transform([&]() { return std::move(b); });
           });
}

Result<std::vector<Brush>> BrushBuilder::createRockFormation(
  const vm::bbox3d& bounds,
  const RockType type,
  const double detail,
  const uint32_t seed,
  const std::string& textureName) const
{
  const auto formation = makeRockFormation(bounds, type, detail, seed);
  return formation
         | std::views::transform([](const auto& points) { return Polyhedron3{points}; })
         | std::views::filter([](const auto& p) { return p.polyhedron(); })
         | std::views::transform(
           [&](const auto& polyhedron) { return createBrush(polyhedron, textureName); })
         | kdl::fold;
}

Result<std::vector<Brush>> BrushBuilder::createRoof(
  const vm::bbox3d& bounds,
  const RoofShape& shape,
  const std::vector<std::vector<vm::vec2d>>& floorPlan,
  const std::string& materialName,
  const std::string& wallMaterialName) const
{
  const auto size = bounds.size();
  if (size.x() <= 0.0 || size.y() <= 0.0)
  {
    return std::vector<Brush>{};
  }

  const auto& [min, max] = bounds;
  const auto eaves = floorPlan.empty() ? std::vector<std::vector<vm::vec2d>>{{
                                           {min.x(), min.y()},
                                           {max.x(), min.y()},
                                           {max.x(), max.y()},
                                           {min.x(), max.y()},
                                         }}
                                       : floorPlan;

  auto fitted = shape;
  if (
    shape.thickness
    && (*shape.thickness >= size.z() || *shape.thickness * 2.0 >= std::min(size.x(), size.y())))
  {
    fitted.thickness = std::nullopt;
  }
  // the walls are the overhang inside the eaves, unless they don't fit
  auto walls = eaves;
  moveWalls(eaves, -shape.overhang)
    | kdl::transform([&](auto moved) { walls = std::move(moved); })
    | kdl::transform_error([&](auto) { fitted.overhang = 0.0; });

  return createRoofOnFloorPlan(
    *this,
    eaves,
    walls,
    roofWallSpeeds(shape.type, walls, shape.direction),
    {},
    fitted,
    [&](double, double) {
      return std::array{min.z(), size.z() - fitted.thickness.value_or(0.0)};
    },
    materialName,
    wallMaterialName);
}

Result<std::vector<Brush>> BrushBuilder::createRoof(
  const std::vector<std::vector<vm::vec2d>>& floorPlan,
  const double z,
  const RoofShape& shape,
  const std::string& materialName,
  const std::string& wallMaterialName,
  const std::vector<bool>& fixedWalls) const
{
  // a roof doesn't rise from a wall that stands against a higher part of the building
  auto speeds = roofWallSpeeds(shape.type, floorPlan, shape.direction);
  contract_pre(fixedWalls.empty() || fixedWalls.size() == speeds.size());
  for (size_t i = 0; i < fixedWalls.size(); ++i)
  {
    speeds[i] = fixedWalls[i] ? 0.0 : speeds[i];
  }

  return moveWalls(floorPlan, shape.overhang, fixedWalls)
         | kdl::and_then([&](const auto& eaves) {
             return createRoofOnFloorPlan(
               *this,
               eaves,
               floorPlan,
               speeds,
               fixedWalls,
               shape,
               [&](const double top, const double rise) {
                 const auto height =
                   shape.type == RoofType::Flat ? shape.rim : shape.pitch * top;
                 return std::array{z - height * rise, height};
               },
               materialName,
               wallMaterialName);
           });
}

Result<Brush> BrushBuilder::createBrush(
  const std::vector<vm::vec3d>& points, const std::string& materialName) const
{
  return createBrush(Polyhedron3{points}, materialName);
}

Result<Brush> BrushBuilder::createBrush(
  const Polyhedron3& polyhedron,
  const std::string& materialName,
  const std::vector<const Brush*>& sourceBrushes) const
{
  if (polyhedron.empty())
  {
    return Error{"Cannot create brush from empty polyhedron"};
  }

  const auto planePoints = [&](const auto* face) {
    if (const auto points = findPointsOnPlane(face->plane(), sourceBrushes))
    {
      return *points;
    }

    const auto* h1 = face->boundary().front();
    const auto* h2 = h1->next();
    const auto* h3 = h2->next();

    return BrushFace::Points{
      h1->origin()->position(),
      h3->origin()->position(),
      h2->origin()->position(),
    };
  };

  return polyhedron.faces() | std::views::transform([&](const auto* face) {
           const auto points = planePoints(face);

           return BrushFace::create(
             points[0],
             points[1],
             points[2],
             materialName,
             m_defaultUvAttributes,
             m_defaultSurfaceAttributes,
             m_mapFormat);
         })
         | kdl::fold | kdl::and_then([&](auto faces) {
             return Brush::create(m_worldBounds, std::move(faces));
           });
}
} // namespace tb::mdl
