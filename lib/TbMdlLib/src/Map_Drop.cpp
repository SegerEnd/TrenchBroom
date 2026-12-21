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

#include "base/Logger.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushNode.h"
#include "mdl/EditorContext.h"
#include "mdl/EntityModel.h"
#include "mdl/EntityNode.h"
#include "mdl/EntityRotation.h"
#include "mdl/GroupNode.h"
#include "mdl/LayerNode.h"
#include "mdl/Map.h"
#include "mdl/Map_Geometry.h"
#include "mdl/Map_Nodes.h"
#include "mdl/ModelUtils.h"
#include "mdl/NodeQueries.h"
#include "mdl/PatchNode.h"
#include "mdl/TagAttribute.h"
#include "mdl/WorldNode.h"

#include "kd/overload.h"
#include "kd/ranges/as_rvalue_view.h"
#include "kd/ranges/to.h"
#include "kd/result.h"
#include "kd/result_fold.h"

#include "vm/mat_ext.h"

#include <algorithm>
#include <ranges>
#include <unordered_map>
#include <utility>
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

/**
 * The brushes of a brush entity form one object because they also move as one in the
 * game. Any other selected node is an object by itself.
 */
std::vector<std::vector<Node*>> collectObjects(const std::vector<Node*>& nodes)
{
  auto result = std::vector<std::vector<Node*>>{};
  auto indices = std::unordered_map<const Node*, size_t>{};
  for (auto* node : nodes)
  {
    const auto* entityNode = dynamic_cast<const EntityNode*>(node->parent());
    const auto [it, isNew] =
      indices.emplace(entityNode ? entityNode : node, result.size());
    if (isNew)
    {
      result.emplace_back();
    }
    result[it->second].push_back(node);
  }
  return result;
}

std::vector<std::vector<vm::vec3d>> collectParts(const std::vector<Node*>& nodes)
{
  auto result = std::vector<std::vector<vm::vec3d>>{};
  for (const auto* node : collectNodesAndDescendants(nodes))
  {
    // shortcut: a patch or a model falls as its convex hull, split it into several hulls
    // if objects must fit into its hollows
    node->accept(kdl::overload(
      [](const WorldNode&) {},
      [](const LayerNode&) {},
      [](const GroupNode&) {},
      [&](const EntityNode& entityNode) {
        if (auto triangles = modelTriangles(entityNode); !triangles.empty())
        {
          result.push_back(std::move(triangles));
        }
      },
      [&](const BrushNode& brushNode) {
        if (!isTransparent(brushNode))
        {
          result.push_back(brushNode.brush().vertexPositions());
        }
      },
      [&](const PatchNode& patchNode) { result.push_back(patchTriangles(patchNode)); }));
  }
  return result;
}

/** Whether the properties of the given entity can store any rotation. */
bool canRotate(const EntityNode& entityNode)
{
  const auto& entity = entityNode.entity();
  const auto [type, propertyKey, usage] = entityRotationInfo(entity);
  const auto hasThreeAngles = type == EntityRotationType::Euler
                              || type == EntityRotationType::Euler_PositivePitchDown
                              || type == EntityRotationType::Mangle;
  return entity.pointEntity() && hasThreeAngles && usage == EntityRotationUsage::Allowed
         && entityNode.entityPropertyConfig().updateAnglePropertyAfterTransform;
}

DropObject createObject(const std::vector<Node*>& nodes)
{
  const auto* entityNode = dynamic_cast<const EntityNode*>(nodes.front());

  auto parts = collectParts(nodes);
  const auto rotates = !parts.empty() && (!entityNode || canRotate(*entityNode));
  if (!rotates)
  {
    // In Quake, these are mostly monsters and items. The game moves them as boxes.
    const auto corners = computeLogicalBounds(nodes).vertices();
    parts.emplace_back(corners.begin(), corners.end());
  }
  return {std::move(parts), rotates};
}

/**
 * The physics leave tiny gaps, shifts and tilts. If the object has landed flat, this
 * removes them so that it lies exactly on the floor and stays on the grid.
 */
vm::mat4x4d straighten(const vm::mat4x4d& transformation, const DropObject& object)
{
  constexpr auto MaxTilt = 0.005;

  const auto rotation = vm::strip_translation(transformation);
  auto straightRotation = rotation;
  for (size_t i = 0; i < 4; ++i)
  {
    straightRotation[i] = vm::round(rotation[i]);
  }
  if (!vm::is_equal(rotation, straightRotation, MaxTilt))
  {
    return transformation;
  }

  const auto center = vm::bbox3d::build(object.parts | std::views::join)->center();
  const auto offset = transformation * center - center;
  const auto straightOffset = vm::vec3d{
    vm::round(offset.x()), vm::round(offset.y()), vm::round(offset.z() * 8.0) / 8.0};
  return vm::translation_matrix(center + straightOffset) * straightRotation
         * vm::translation_matrix(-center);
}

Result<std::vector<std::pair<Node*, NodeContents>>> transformObject(
  Map& map, const std::vector<Node*>& nodes, const vm::mat4x4d& transformation)
{
  return transformNodes(map, nodes, transformation)
         | kdl::transform([&](auto nodesToUpdate) {
             for (auto& [node, contents] : nodesToUpdate)
             {
               // Entities usually rotate about the center of their bounds, but a model
               // rotates about the origin of its entity.
               const auto* entityNode = dynamic_cast<const EntityNode*>(node);
               if (entityNode && canRotate(*entityNode))
               {
                 std::get<Entity>(contents.get())
                   .setOrigin(transformation * entityNode->entity().origin());
               }
             }
             return nodesToUpdate;
           });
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

std::vector<DropFrame> simulateDrop(const Map& map)
{
  const auto objects = collectObjects(map.selection().nodes)
                       | std::views::transform(createObject)
                       | kdl::ranges::to<std::vector>();

  auto frames = dropObjects(objects, collectDropObstacles(map), map.worldBounds());
  auto lastFrame = frames.back();
  for (size_t i = 0; i < objects.size(); ++i)
  {
    lastFrame[i] = straighten(lastFrame[i], objects[i]);
    if (lastFrame[i] == vm::mat4x4d::identity())
    {
      for (auto& frame : frames)
      {
        frame[i] = lastFrame[i];
      }
    }
  }

  // The physics take a while to notice that everything has come to rest
  const auto isAtRest = [&](const DropFrame& frame) {
    return std::ranges::equal(frame, lastFrame, [](const auto& lhs, const auto& rhs) {
      return vm::is_equal(lhs, rhs, 0.1);
    });
  };
  while (!frames.empty() && isAtRest(frames.back()))
  {
    frames.pop_back();
  }
  frames.push_back(std::move(lastFrame));
  return frames;
}

bool applyDropFrame(Map& map, const DropFrame& frame)
{
  const auto& selectedNodes = map.selection().nodes;
  const auto objects = collectObjects(selectedNodes);

  auto results = std::vector<Result<std::vector<std::pair<Node*, NodeContents>>>>{};
  for (size_t i = 0; i < objects.size(); ++i)
  {
    if (frame[i] != vm::mat4x4d::identity())
    {
      results.push_back(transformObject(map, objects[i], frame[i]));
    }
  }

  const auto success =
    std::move(results) | kdl::fold | kdl::transform([&](auto nodesToUpdate) {
      return !nodesToUpdate.empty()
             && updateNodeContents(
               map,
               "Drop Objects",
               nodesToUpdate | std::views::join | kdl::views::as_rvalue
                 | kdl::ranges::to<std::vector>(),
               collectContainingGroups(selectedNodes));
    })
    | kdl::transform_error([&](const auto& e) {
        map.logger().error() << "Could not drop objects: " << e;
        return false;
      })
    | kdl::value();

  if (success)
  {
    map.pushRepeatableCommand([&]() { dropSelection(map); });
  }
  return success;
}

bool dropSelection(Map& map)
{
  return applyDropFrame(map, simulateDrop(map).back());
}

} // namespace tb::mdl
