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


#pragma once

#include "vm/vec.h"

#include <vector>

namespace tb::mdl
{

/**
 * Returns the outline of the area that the given convex polygons cover together, such as
 * the walls of a building seen from above. Every part of the outline is a loop in
 * counter-clockwise order, and every hole is a loop in clockwise order. Consecutive edges
 * of a loop are never collinear, and loops only touch each other at single points.
 *
 * @param polygons convex polygons in counter-clockwise order
 */
std::vector<std::vector<vm::vec2d>> computeFloorPlan(
  const std::vector<std::vector<vm::vec2d>>& polygons);

/**
 * Returns the outline of the area that is in one floor plan and not in the other. A
 * floor plan is an outline as computeFloorPlan returns it.
 */
std::vector<std::vector<vm::vec2d>> subtractFloorPlan(
  const std::vector<std::vector<vm::vec2d>>& lhs,
  const std::vector<std::vector<vm::vec2d>>& rhs);

/** Whether the point is inside a part of the floor plan and not in one of its holes. */
bool floorPlanContains(
  const std::vector<std::vector<vm::vec2d>>& floorPlan, const vm::vec2d& point);

/**
 * Returns the parts of a floor plan, each as its counter-clockwise loop followed by the
 * clockwise loops of its holes.
 */
std::vector<std::vector<std::vector<vm::vec2d>>> splitFloorPlan(
  const std::vector<std::vector<vm::vec2d>>& floorPlan);

/**
 * Returns the outer loops of a floor plan: the holes are filled, together with any part
 * that lies in them.
 */
std::vector<std::vector<vm::vec2d>> fillFloorPlan(
  const std::vector<std::vector<vm::vec2d>>& floorPlan);

/**
 * A point at the given distance beside the middle of the wall from start to end: on its
 * left, where a floor plan has its area, if the distance is positive, and on its right
 * otherwise.
 */
vm::vec2d besideWall(const vm::vec2d& start, const vm::vec2d& end, double distance);

/** The area of a loop: positive if it is counter-clockwise, negative if it is clockwise.
 */
double signedArea(const std::vector<vm::vec2d>& loop);

} // namespace tb::mdl
