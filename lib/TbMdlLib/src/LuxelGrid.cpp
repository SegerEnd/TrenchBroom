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

#include "mdl/LuxelGrid.h"

#include "mdl/BrushNode.h"
#include "mdl/Entity.h"
#include "mdl/EntityNodeBase.h"
#include "mdl/Map.h"
#include "mdl/Node.h"
#include "mdl/WorldNode.h"

#include "kd/string_utils.h"

#include <optional>
#include <string>

namespace tb::mdl
{
namespace
{

std::optional<float> sizeProperty(const Entity& entity, const std::string& key)
{
  if (const auto* value = entity.property(key))
  {
    if (const auto size = kdl::str_to_float(*value))
    {
      // a size of zero or less would put an infinite number of samples on a face, which
      // the compilers reject, so treat it as if the property were absent
      if (*size > 0.0f)
      {
        return *size;
      }
    }
  }
  return std::nullopt;
}

/**
 * The layout which the given entity asks for, or nothing if it asks for none and so
 * leaves the layout of its faces to the world.
 */
std::optional<LuxelGrid> requestedLuxelGrid(const Entity& entity)
{
  // asking for a size in world units is what selects the decoupled layout, so the
  // property is looked up first
  if (const auto worldUnits = sizeProperty(entity, "_world_units_per_luxel"))
  {
    return LuxelGrid{*worldUnits, true};
  }

  if (const auto texels = sizeProperty(entity, "_lightmap_scale"))
  {
    return LuxelGrid{*texels, false};
  }

  return std::nullopt;
}

} // namespace

LuxelGrid luxelGrid(const Map& map)
{
  return requestedLuxelGrid(map.worldNode().entity()).value_or(LuxelGrid{});
}

LuxelGrid luxelGrid(const BrushNode& brushNode)
{
  // walking up reaches the brush entity first and the world last, so the nearer one wins
  for (const auto* node = static_cast<const Node*>(&brushNode); node != nullptr;
       node = node->parent())
  {
    if (const auto* entityNode = dynamic_cast<const EntityNodeBase*>(node))
    {
      if (const auto grid = requestedLuxelGrid(entityNode->entity()))
      {
        return *grid;
      }
    }
  }

  return LuxelGrid{};
}

} // namespace tb::mdl
