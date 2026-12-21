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


#include "mdl/BrushShatter.h"

#include "mdl/Brush.h"
#include "mdl/BrushFace.h"
#include "mdl/MapFormat.h"
#include "mdl/RandomStream.h"
#include "mdl/SurfaceAttributes.h"
#include "mdl/UvAttributes.h"

#include "kd/result.h"
#include "kd/result_fold.h"

#include "vm/plane.h"

#include <algorithm>
#include <ranges>

namespace tb::mdl
{
namespace
{

/** Returns fewer points if no more of them fit into the brush. */
std::vector<vm::vec3d> randomPointsInBrush(
  const Brush& brush,
  const std::optional<vm::vec3d>& impact,
  const size_t count,
  RandomStream stream)
{
  constexpr auto MinDistance = 4.0; // prevents splinters
  constexpr auto MaxMisses = size_t{10'000};

  const auto& [min, max] = brush.bounds();
  auto points = std::vector<vm::vec3d>{};
  for (size_t misses = 0; points.size() < count && misses < MaxMisses;)
  {
    const auto x = stream.next(min.x(), max.x());
    const auto y = stream.next(min.y(), max.y());
    const auto z = stream.next(min.z(), max.z());
    auto point = vm::vec3d{x, y, z};
    if (impact)
    {
      point = *impact + (point - *impact) * stream.next();
    }

    const auto isTooClose = [&](const auto& other) {
      return vm::distance(point, other) < MinDistance;
    };
    if (brush.containsPoint(point) && std::ranges::none_of(points, isTooClose))
    {
      points.push_back(point);
      misses = 0;
    }
    else
    {
      ++misses;
    }
  }
  return points;
}

/** The face halfway between the points that cuts off the side of the other point. */
Result<BrushFace> createCut(
  const vm::vec3d& point,
  const vm::vec3d& otherPoint,
  const std::string& materialName,
  const UvAttributes& uvAttributes,
  const SurfaceAttributes& surfaceAttributes,
  const MapFormat mapFormat)
{
  constexpr auto PlanePointDistance = 64.0;

  const auto normal = vm::normalize(otherPoint - point);
  const auto center = (point + otherPoint) / 2.0;
  const auto right =
    vm::normalize(vm::cross(normal, vm::get_abs_max_component_axis(normal, 2)));
  const auto up = vm::cross(normal, right);

  return BrushFace::create(
    center,
    center + up * PlanePointDistance,
    center + right * PlanePointDistance,
    materialName,
    uvAttributes,
    surfaceAttributes,
    mapFormat);
}

} // namespace

Result<std::vector<Brush>> shatterBrush(
  const Brush& brush,
  const MapFormat mapFormat,
  const vm::bbox3d& worldBounds,
  const std::string& cutMaterialName,
  const UvAttributes& cutUvAttributes,
  const std::optional<vm::vec3d>& impact,
  const size_t pieceCount,
  const uint32_t seed)
{
  const auto points = randomPointsInBrush(brush, impact, pieceCount, RandomStream{seed});
  if (points.size() < 2)
  {
    return std::vector{brush};
  }

  // Quake 2 compilers need every face of a brush to have the same contents
  const auto cutSurfaceAttributes =
    SurfaceAttributes{.contents = brush.face(0).surfaceAttributes().contents};

  return points | std::views::transform([&](const auto& point) {
           return points
                  | std::views::filter([&](const auto& other) { return other != point; })
                  | std::views::transform([&](const auto& other) {
                      return createCut(
                        point,
                        other,
                        cutMaterialName,
                        cutUvAttributes,
                        cutSurfaceAttributes,
                        mapFormat);
                    })
                  | kdl::fold | kdl::and_then([&](auto faces) {
                      faces.insert(
                        faces.end(), brush.faces().begin(), brush.faces().end());
                      return Brush::create(worldBounds, std::move(faces));
                    });
         })
         | kdl::fold;
}

} // namespace tb::mdl
