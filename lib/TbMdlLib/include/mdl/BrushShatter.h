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

#include "vm/bbox.h"
#include "vm/vec.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace tb::mdl
{
class Brush;
struct UvAttributes;
enum class MapFormat;

/**
 * Cuts the brush into pieces that look like broken rock and fill the brush exactly.
 *
 * Every piece belongs to a random point in the brush and contains everything that is
 * closer to that point than to the others, i.e. the pieces form a Voronoi diagram. If an
 * impact is given, the points gather around it, so the pieces are smaller there.
 *
 * The outside of the pieces keeps the materials of the brush, the cuts between them get
 * the given material and the content flags of the brush. There are fewer pieces than
 * requested if they would get too small.
 */
Result<std::vector<Brush>> shatterBrush(
  const Brush& brush,
  MapFormat mapFormat,
  const vm::bbox3d& worldBounds,
  const std::string& cutMaterialName,
  const UvAttributes& cutUvAttributes,
  const std::optional<vm::vec3d>& impact,
  size_t pieceCount,
  uint32_t seed);

} // namespace tb::mdl
