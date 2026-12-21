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

#include "vm/bbox.h"
#include "vm/mat.h"
#include "vm/vec.h"

#include <vector>

namespace tb::mdl
{
class Brush;

/** Where the falling brushes are at one moment: one transformation per brush. */
using DropFrame = std::vector<vm::mat4x4d>;

inline constexpr auto DropFramesPerSecond = 60;

/**
 * Lets the given brushes fall onto the obstacles and onto each other. At first, they move
 * away from the given origin at the given speed, in units per second.
 *
 * Returns every frame of the fall. In the first frame, the brushes haven't moved. The
 * fall ends when all brushes have come to rest, when a brush is about to leave the world
 * bounds, or after ten seconds.
 */
std::vector<DropFrame> dropBrushes(
  const std::vector<const Brush*>& brushes,
  const std::vector<const Brush*>& obstacles,
  const vm::bbox3d& worldBounds,
  const vm::vec3d& pushOrigin,
  double pushSpeed);

} // namespace tb::mdl
