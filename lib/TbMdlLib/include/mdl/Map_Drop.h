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

#include "mdl/ObjectDrop.h"

#include <vector>

namespace tb::mdl
{
class Map;

/**
 * Collects everything that stops falling objects: all brushes, patches and models that
 * are visible and not selected, except for transparent ones such as triggers or liquids.
 */
DropObstacles collectDropObstacles(const Map& map);

/**
 * Lets the selected objects fall until they come to rest on the objects around them and
 * on each other. A group and the brushes of a brush entity fall as one object. Entities
 * only tip over if their properties can store such a rotation.
 *
 * Returns every frame of the fall without changing the map. Objects that find no ground
 * don't move.
 */
std::vector<DropFrame> simulateDrop(const Map& map);

/**
 * Moves the selected objects to where they are in the given frame of their fall. Returns
 * false if no object has moved.
 */
bool applyDropFrame(Map& map, const DropFrame& frame);

/** Moves the selected objects to where they are at the end of their fall. */
bool dropSelection(Map& map);

} // namespace tb::mdl
