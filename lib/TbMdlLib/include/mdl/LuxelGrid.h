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

namespace tb::mdl
{
class BrushNode;
class Map;

/**
 * The layout of the lightmap samples which the light compiler will place on the faces of
 * the map. The compilers know two layouts, and they measure the distance between two
 * samples in different spaces:
 *
 * - the classic layout spaces the samples evenly in the UV space of the face, so that the
 *   scale, the offset and the rotation of its material all carry over to its lighting;
 * - the decoupled layout spaces them evenly in world space along the two axes across
 *   which the face lies, which detaches the resolution of its lighting from its material.
 *   The light compiler only uses it when it is asked to, and it stores the result in the
 *   DECOUPLED_LM lump of the compiled map.
 *
 * @see https://github.com/ericwa/ericw-tools/blob/main/common/bsputils.cc
 */
struct LuxelGrid
{
  /** The distance between two samples, in texels or in world units. */
  float size = DefaultSize;
  /** Whether the size is measured in world units rather than in texels. */
  bool worldSpace = false;

  /** The distance the compilers use when the map doesn't ask for another one. */
  static constexpr float DefaultSize = 16.0f;

  friend bool operator==(const LuxelGrid& lhs, const LuxelGrid& rhs) = default;
};

/**
 * Returns the layout which the light compiler will use for the faces of the given map,
 * read from the properties of its worldspawn.
 *
 * This is the layout of every face whose brush entity doesn't ask for one of its own; use
 * the overload taking a brush to account for those.
 */
LuxelGrid luxelGrid(const Map& map);

/**
 * Returns the layout which the light compiler will use for the faces of the given brush:
 * the one its brush entity asks for, or the one of the world if it asks for none.
 */
LuxelGrid luxelGrid(const BrushNode& brushNode);

} // namespace tb::mdl
