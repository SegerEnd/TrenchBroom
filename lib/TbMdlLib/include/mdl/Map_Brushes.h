/*
 Copyright (C) 2025 Kristian Duske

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

#include "vm/plane.h"
#include "vm/util.h"
#include "vm/vec.h"

#include <optional>
#include <string>
#include <vector>

namespace tb::mdl
{
struct UvAttributes;
class Map;
struct UvCoordSystemSnapshot;

enum class UvAxis;
enum class UvSign;
enum class UvPolicy;
enum class UvFitMode;
struct RoofShape;

struct UpdateBrushFaceAttributes;

enum class WrapStyle;

enum class UvJustifyDirection
{
  Left,
  Right,
  Up,
  Down,
};

enum class UvFitDirection
{
  Horizontal,
  Vertical,
};

bool createBrush(Map& map, const std::vector<vm::vec3d>& points);

/**
 * Returns the outline of every building that the selected brushes form when seen from
 * above. The rooms inside the walls are filled, and a building that stands inside another
 * one is part of it.
 */
std::vector<std::vector<vm::vec2d>> computeSelectionOutlines(const Map& map);

/**
 * Returns the material that covers the most of the upright faces of the selected brushes
 * that stand on a level face, such as walls, gable walls and rims but not the slopes of a
 * hollow roof, or the current material if there are none.
 */
std::string selectionWallMaterialName(const Map& map);

/**
 * A roof for a part of a building: the floor plan that it covers, the height at which the
 * walls of that part end, for every wall of the floor plan whether it stands against a
 * higher part, and the material of the walls.
 */
struct RoofPlan
{
  std::vector<std::vector<vm::vec2d>> floorPlan;
  double z;
  std::vector<bool> fixedWalls;
  std::string wallMaterialName;
};

/**
 * Returns the roofs for the selected brushes, such as the walls of buildings. Every
 * separate building gets a roof, and so does every part of a building whose walls end at
 * a different height, at the top of its walls. The roof of a lower part stops at the
 * walls of a higher part. If a building has rooms, a part without a room of its own, such
 * as a chimney, gets no roof. A brush that another one stands on, such as a floor, only
 * fills in the outline of a building without rooms.
 */
std::vector<RoofPlan> computeRoofPlans(const Map& map);

/**
 * Adds a roof of the given shape for each of the given plans, and selects them. The roofs
 * have the current material, and if a group name is given, every roof gets a group of
 * its own with that name.
 *
 * @return true if a roof was added
 */
bool addRoof(
  Map& map,
  const std::vector<RoofPlan>& plans,
  const RoofShape& shape,
  const std::optional<std::string>& groupName);

bool setBrushFaceAttributes(Map& map, const UpdateBrushFaceAttributes& update);

bool copyUv(
  Map& map,
  const UvCoordSystemSnapshot& coordSystemSnapshot,
  const UvAttributes& uvAttributes,
  const vm::plane3d& sourceFacePlane,
  WrapStyle wrapStyle);

bool translateUv(
  Map& map,
  const vm::vec3f& cameraUp,
  const vm::vec3f& cameraRight,
  const vm::vec2f& delta);

bool rotateUv(Map& map, float angle);

bool shearUv(Map& map, const vm::vec2f& factors);

bool flipUv(
  Map& map,
  const vm::vec3f& cameraUp,
  const vm::vec3f& cameraRight,
  vm::direction cameraRelativeFlipDirection);

void alignUv(Map& map, UvPolicy uvPolicy);
void justifyUv(Map& map, UvJustifyDirection uvJustifyDirection, UvPolicy uvPolicy);
void fitUv(
  Map& map, UvFitDirection uvFitDirection, UvPolicy uvPolicy, UvFitMode uvFitMode);
void autoFitUv(Map& map);

} // namespace tb::mdl
