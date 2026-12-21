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

struct DropObject
{
  /** The corners of each convex part. The parts move as one. */
  std::vector<std::vector<vm::vec3d>> parts;
  /** Whether the object can turn and tip over. */
  bool canRotate = true;
  /** The velocity at the beginning of the fall, in units per second. */
  vm::vec3d velocity = vm::vec3d{0, 0, 0};
};

struct DropObstacles
{
  /** The corners of each solid convex part. */
  std::vector<std::vector<vm::vec3d>> parts;
  /** The corners of thin triangles, three for each triangle. */
  std::vector<vm::vec3d> triangles;
};

/** Where the falling objects are at one moment: one transformation per object. */
using DropFrame = std::vector<vm::mat4x4d>;

inline constexpr auto DropFramesPerSecond = 60;

/**
 * Lets the given objects fall onto the obstacles and onto each other.
 *
 * Returns every frame of the fall. In the first frame, the objects haven't moved. The
 * fall ends when all objects have come to rest, or after ten seconds. An object that
 * falls out of the world goes back to where it was.
 */
std::vector<DropFrame> dropObjects(
  const std::vector<DropObject>& objects,
  const DropObstacles& obstacles,
  const vm::bbox3d& worldBounds);

} // namespace tb::mdl
