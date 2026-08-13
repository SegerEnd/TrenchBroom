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

#include "mdl/BrushBuilder.h"
#include "mdl/BrushNode.h"
#include "mdl/CatchConfig.h"
#include "mdl/Entity.h"
#include "mdl/EntityNode.h"
#include "mdl/EntityNodeBase.h"
#include "mdl/Group.h"
#include "mdl/GroupNode.h"
#include "mdl/LayerNode.h"
#include "mdl/LuxelGrid.h"
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/WorldNode.h"

#include "kd/result.h"

#include "vm/bbox.h"

#include <memory>
#include <string>

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{
namespace
{

const auto worldBounds = vm::bbox3d{8192.0};

void setProperty(
  EntityNodeBase& entityNode, const std::string& key, const std::string& value)
{
  auto entity = entityNode.entity();
  entity.addOrUpdateProperty(key, value);
  entityNode.setEntity(std::move(entity));
}

void setWorldspawnProperty(Map& map, const std::string& key, const std::string& value)
{
  setProperty(map.worldNode(), key, value);
}

BrushNode* createBrush(const WorldNode& worldNode)
{
  auto builder = BrushBuilder{worldNode.mapFormat(), worldBounds};
  return new BrushNode{builder.createCube(32.0, "sometex") | kdl::value()};
}

} // namespace

TEST_CASE("luxelGrid")
{
  auto fixture = MapFixture{};
  auto& map = fixture.create(QuakeFixtureConfig);

  SECTION("a map which asks for nothing gets the layout the compilers default to")
  {
    const auto grid = luxelGrid(map);
    CHECK(grid.size == 16.0f);
    CHECK_FALSE(grid.worldSpace);
  }

  SECTION("\"_lightmap_scale\" sets the spacing in texels")
  {
    setWorldspawnProperty(map, "_lightmap_scale", "8");

    const auto grid = luxelGrid(map);
    CHECK(grid.size == 8.0f);
    CHECK_FALSE(grid.worldSpace);
  }

  SECTION("\"_world_units_per_luxel\" sets the spacing in world units")
  {
    setWorldspawnProperty(map, "_world_units_per_luxel", "4");

    const auto grid = luxelGrid(map);
    CHECK(grid.size == 4.0f);
    CHECK(grid.worldSpace);
  }

  SECTION("asking for world units wins, because it selects the decoupled layout")
  {
    setWorldspawnProperty(map, "_lightmap_scale", "8");
    setWorldspawnProperty(map, "_world_units_per_luxel", "4");

    const auto grid = luxelGrid(map);
    CHECK(grid.size == 4.0f);
    CHECK(grid.worldSpace);
  }

  SECTION("a size which would put infinitely many samples on a face is ignored")
  {
    setWorldspawnProperty(map, "_lightmap_scale", "0");

    const auto grid = luxelGrid(map);
    CHECK(grid.size == 16.0f);
    CHECK_FALSE(grid.worldSpace);
  }

  SECTION("a size which is not a number at all is ignored")
  {
    setWorldspawnProperty(map, "_world_units_per_luxel", "yes please");

    const auto grid = luxelGrid(map);
    CHECK(grid.size == 16.0f);
    CHECK_FALSE(grid.worldSpace);
  }

  SECTION("a negative size falls back to the next property")
  {
    setWorldspawnProperty(map, "_world_units_per_luxel", "-4");
    setWorldspawnProperty(map, "_lightmap_scale", "8");

    const auto grid = luxelGrid(map);
    CHECK(grid.size == 8.0f);
    CHECK_FALSE(grid.worldSpace);
  }
}

TEST_CASE("luxelGrid of a brush")
{
  auto fixture = MapFixture{};
  auto& map = fixture.create(QuakeFixtureConfig);
  auto& worldNode = map.worldNode();

  auto* worldBrushNode = createBrush(worldNode);
  worldNode.defaultLayer()->addChild(worldBrushNode);

  auto* entityNode = new EntityNode{Entity{}};
  auto* entityBrushNode = createBrush(worldNode);
  entityNode->addChild(entityBrushNode);
  worldNode.defaultLayer()->addChild(entityNode);

  setWorldspawnProperty(map, "_lightmap_scale", "8");

  SECTION("a brush of the world is sampled on the layout of the world")
  {
    CHECK(luxelGrid(*worldBrushNode) == LuxelGrid{8.0f, false});
  }

  SECTION("a brush entity which asks for no layout inherits the one of the world")
  {
    CHECK(luxelGrid(*entityBrushNode) == LuxelGrid{8.0f, false});
  }

  SECTION("a brush entity overrides the layout of the world for its own brushes")
  {
    setProperty(*entityNode, "_world_units_per_luxel", "4");

    CHECK(luxelGrid(*entityBrushNode) == LuxelGrid{4.0f, true});
    CHECK(luxelGrid(*worldBrushNode) == LuxelGrid{8.0f, false});
  }

  SECTION("a size the compilers reject falls back to the layout of the world")
  {
    setProperty(*entityNode, "_world_units_per_luxel", "0");

    CHECK(luxelGrid(*entityBrushNode) == LuxelGrid{8.0f, false});
  }

  SECTION("a group carries no layout of its own, so its brushes are the world's")
  {
    auto* groupNode = new GroupNode{Group{"somegroup"}};
    auto* groupedBrushNode = createBrush(worldNode);
    groupNode->addChild(groupedBrushNode);
    worldNode.defaultLayer()->addChild(groupNode);

    CHECK(luxelGrid(*groupedBrushNode) == LuxelGrid{8.0f, false});
  }

  SECTION("a brush entity in a group still chooses the layout of its own brushes")
  {
    auto* groupNode = new GroupNode{Group{"somegroup"}};
    auto* groupedEntityNode = new EntityNode{Entity{}};
    auto* groupedBrushNode = createBrush(worldNode);
    groupedEntityNode->addChild(groupedBrushNode);
    groupNode->addChild(groupedEntityNode);
    worldNode.defaultLayer()->addChild(groupNode);

    setProperty(*groupedEntityNode, "_world_units_per_luxel", "4");

    CHECK(luxelGrid(*groupedBrushNode) == LuxelGrid{4.0f, true});
  }

  SECTION("a brush which is in no map at all gets the layout the compilers default to")
  {
    const auto detachedBrushNode = std::unique_ptr<BrushNode>{createBrush(worldNode)};

    CHECK(luxelGrid(*detachedBrushNode) == LuxelGrid{});
  }
}

} // namespace tb::mdl
