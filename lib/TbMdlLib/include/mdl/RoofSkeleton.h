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

#include "base/Result.h"

#include "vm/vec.h"

#include <vector>

namespace tb::mdl
{

/**
 * The area that one wall of a floor plan sweeps over while it moves inward, between two
 * events. It is a convex quadrilateral in counter-clockwise order: the wall's start and
 * end at the earlier time, then its end and start at the later time, where the start and
 * end can be the same point. Its corners are (x, y, t), where t is the time at which the
 * wall passed the corner.
 */
struct RoofBand
{
  size_t wall;
  std::vector<vm::vec3d> corners;
};

/**
 * Computes the straight skeleton of a floor plan, cut into bands. A roof whose height
 * grows with t over every band is a hip roof that is equally steep on all sides.
 *
 * Every wall moves inward and parallel to itself at its own speed, so every corner moves
 * along a straight line. A wall with speed 0 stays where it is and becomes a gable. When
 * a wall shrinks to nothing, its neighbours meet; when a corner hits a wall on the other
 * side, the floor plan splits in two; when two opposite walls meet, the part between them
 * ends in a ridge. A band ends whenever one of its two corners ends.
 *
 * @param loops the outline of the floor plan: the outside counter-clockwise and every
 * hole clockwise, without collinear consecutive walls
 * @param speeds the speed of every wall, in the order of the loops; all 1 if empty
 */
Result<std::vector<RoofBand>> computeRoofBands(
  const std::vector<std::vector<vm::vec2d>>& loops,
  const std::vector<double>& speeds = {});

} // namespace tb::mdl
