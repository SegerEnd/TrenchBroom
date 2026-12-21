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

#include "mdl/Map_Drop.h"

#include "mdl/BrushFace.h"
#include "mdl/BrushNode.h"
#include "mdl/EditorContext.h"
#include "mdl/EntityModel.h"
#include "mdl/EntityNode.h"
#include "mdl/GroupNode.h"
#include "mdl/LayerNode.h"
#include "mdl/Map.h"
#include "mdl/ModelUtils.h"
#include "mdl/NodeQueries.h"
#include "mdl/PatchNode.h"
#include "mdl/TagAttribute.h"
#include "mdl/WorldNode.h"

#include "kd/overload.h"
#include "kd/ranges/to.h"

#include <algorithm>
#include <ranges>
#include <vector>

namespace tb::mdl
{
namespace
{

/** Triggers, clip brushes, liquids etc. are transparent and don't stop anything. */
bool isTransparent(const BrushNode& brushNode)
{
  const auto hasTag = [](const auto& taggable) {
    return taggable.hasAttribute(TagAttributes::Transparency);
  };
  return hasTag(brushNode) || std::ranges::all_of(brushNode.brush().faces(), hasTag);
}

std::vector<vm::vec3d> patchTriangles(const PatchNode& patchNode)
{
  const auto& grid = patchNode.grid();

  auto result = std::vector<vm::vec3d>{};
  for (size_t row = 0; row < grid.quadRowCount(); ++row)
  {
    for (size_t col = 0; col < grid.quadColumnCount(); ++col)
    {
      const auto& v0 = grid.point(row, col).position;
      const auto& v1 = grid.point(row, col + 1).position;
      const auto& v2 = grid.point(row + 1, col + 1).position;
      const auto& v3 = grid.point(row + 1, col).position;
      result.insert(result.end(), {v0, v1, v2, v2, v3, v0});
    }
  }
  return result;
}

/** Sprites turn towards the camera, so they have no shape in the world. */
std::vector<vm::vec3d> modelTriangles(const EntityNode& entityNode)
{
  const auto& entity = entityNode.entity();
  const auto* frame = entity.modelFrame();
  if (!frame || entity.model()->data()->orientation() != Orientation::Oriented)
  {
    return {};
  }

  const auto& transformation = entity.modelTransformation(
    entityNode.entityPropertyConfig().defaultModelScaleExpression);
  return frame->triangles() | std::views::transform([&](const auto& corner) {
           return transformation * vm::vec3d{corner};
         })
         | kdl::ranges::to<std::vector>();
}

} // namespace

DropObstacles collectDropObstacles(const Map& map)
{
  const auto isObstacle = [&](const Node& node) {
    return !node.transitivelySelected() && map.editorContext().visible(node);
  };

  // shortcut: takes about two seconds per million triangles, leave out those far away if
  // maps get that large
  auto result = DropObstacles{};
  const auto addTriangles = [&](const auto& triangles) {
    result.triangles.insert(result.triangles.end(), triangles.begin(), triangles.end());
  };

  for (const auto* node : collectDescendants(std::vector{&map.worldNode()}, isObstacle))
  {
    node->accept(kdl::overload(
      [](const WorldNode&) {},
      [](const LayerNode&) {},
      [](const GroupNode&) {},
      [&](const EntityNode& entityNode) { addTriangles(modelTriangles(entityNode)); },
      [&](const BrushNode& brushNode) {
        if (!isTransparent(brushNode))
        {
          result.parts.push_back(brushNode.brush().vertexPositions());
        }
      },
      [&](const PatchNode& patchNode) {
        if (!patchNode.hasAttribute(TagAttributes::Transparency))
        {
          addTriangles(patchTriangles(patchNode));
        }
      }));
  }
  return result;
}

} // namespace tb::mdl
