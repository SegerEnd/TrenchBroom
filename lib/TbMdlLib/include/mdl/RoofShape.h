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

#include "mdl/RoofType.h"

#include "vm/vec.h"

#include <optional>

namespace tb::mdl
{

/** What a roof looks like, apart from where it is and how large it is. */
struct RoofShape
{
  RoofType type = RoofType::Gable;

  /**
   * The vertical thickness of a hollow roof, whose open sides are closed by walls. A
   * solid roof has none. A flat roof with a thickness is a slab with a rim around it, and
   * one without is a solid block.
   */
  std::optional<double> thickness = std::nullopt;

  /**
   * The axis direction in which the roof rises. Gable, gambrel and barrel roofs also rise
   * from the opposite side, and roofs that rise from all sides ignore it.
   */
  std::optional<vm::vec3d> direction = std::nullopt;

  /**
   * How far the eaves stick out past the walls, also at the gables. They continue the
   * roof at its pitch, lower than the top of the walls, so that the roof above the walls
   * stays the same.
   */
  double overhang = 0.0;

  /**
   * How many times as high above the eaves the top of a roof that is put on walls is as
   * it is far from them. A roof that fills bounds is as high as they are instead.
   */
  double pitch = 1.0;

  /**
   * How high the rim around a flat roof that is put on walls is. A roof that fills
   * bounds is as high as they are instead.
   */
  double rim = 0.0;

  bool operator==(const RoofShape&) const = default;
};

} // namespace tb::mdl
