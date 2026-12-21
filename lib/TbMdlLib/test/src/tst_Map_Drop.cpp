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

#include "gl/IndexRangeMapBuilder.h"
#include "gl/PrimType.h"
#include "mdl/AssetManager.h"
#include "mdl/BrushBuilder.h"
#include "mdl/BrushNode.h"
#include "mdl/CatchConfig.h"
#include "mdl/Entity.h"
#include "mdl/EntityDefinition.h"
#include "mdl/EntityDefinitionManager.h"
#include "mdl/EntityModel.h"
#include "mdl/EntityModelDataResource.h"
#include "mdl/EntityNode.h"
#include "mdl/GroupNode.h"
#include "mdl/LayerNode.h"
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/Map_Drop.h"
#include "mdl/Map_Geometry.h"
#include "mdl/Map_Groups.h"
#include "mdl/Map_NodeVisibility.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/PatchNode.h"
#include "mdl/Tag.h"
#include "mdl/TagAttribute.h"
#include "mdl/TagMatcher.h"
#include "mdl/TestFactory.h"
#include "mdl/WorldNode.h"

#include "kd/result.h"

#include "vm/bbox.h"
#include "vm/mat_ext.h"
#include "vm/vec.h"

#include <algorithm>
#include <memory>
#include <string>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

namespace tb::mdl
{
namespace
{

/** A model of a box, made of its bottom and its top. */
EntityModel createBoxModel(const vm::bbox3f& bounds)
{
  auto size = gl::IndexRangeMap::Size{};
  size.inc(gl::PrimType::Triangles, 4);

  auto builder = gl::IndexRangeMapBuilder<EntityModelVertex::Type>{12, size};
  for (const auto z : {bounds.min.z(), bounds.max.z()})
  {
    const auto corner = [&](const float x, const float y) {
      return EntityModelVertex{{x, y, z}, {0, 0}};
    };
    const auto a = corner(bounds.min.x(), bounds.min.y());
    const auto b = corner(bounds.max.x(), bounds.min.y());
    const auto c = corner(bounds.max.x(), bounds.max.y());
    const auto d = corner(bounds.min.x(), bounds.max.y());
    builder.addTriangle(a, b, c);
    builder.addTriangle(c, d, a);
  }

  auto data = EntityModelData{PitchType::Normal, Orientation::Oriented};
  auto& frame = data.addFrame("frame", bounds);
  data.addSurface("surface", 1).addMesh(frame, builder.vertices(), builder.indices());
  return EntityModel{"box", createEntityModelDataResource(std::move(data))};
}

} // namespace

TEST_CASE("Map_Drop")
{
  using Catch::Matchers::WithinAbs;

  auto fixtureConfig = MapFixtureConfig{};
  fixtureConfig.gameInfo.gameConfig.smartTags = {SmartTag{
    "liquid",
    {TagAttributes::Transparency},
    std::make_unique<MaterialNameTagMatcher>("water")}};

  auto fixture = MapFixture{};
  auto& map = fixture.create(std::move(fixtureConfig));

  const auto createCuboid =
    [&](const vm::bbox3d& bounds, const std::string& materialName = "material") {
      const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
      return std::make_unique<BrushNode>(
        builder.createCuboid(bounds, materialName) | kdl::value());
    };
  const auto addCuboid = [&](const auto&... args) {
    return addNode(map, parentForNodes(map), createCuboid(args...));
  };
  const auto addEntity = [&](std::vector<EntityProperty> properties) {
    return addNode(
      map,
      parentForNodes(map),
      std::make_unique<EntityNode>(Entity{std::move(properties)}));
  };

  map.assetManager().entityDefinitionManager().setDefinitions({
    {"prop", {}, {}, {}, PointEntityDefinition{{{-8, -8, 0}, {8, 8, 64}}, {}, {}}},
    {"monster",
     {},
     {},
     {},
     PointEntityDefinition{{{-16, -16, -24}, {16, 16, 40}}, {}, {}}},
  });

  auto* floor = addCuboid(vm::bbox3d{{-512, -512, -16}, {512, 512, 0}});

  SECTION("collectDropObstacles")
  {
    CHECK(collectDropObstacles(map).parts.size() == 1);
    CHECK(collectDropObstacles(map).triangles.empty());

    SECTION("transparent brushes are not solid")
    {
      addCuboid(vm::bbox3d{32.0}, "water");
      CHECK(collectDropObstacles(map).parts.size() == 1);
    }

    SECTION("hidden brushes are not solid")
    {
      hideNodes(map, {floor});
      CHECK(collectDropObstacles(map).parts.empty());
    }

    SECTION("brushes in a selected group are not solid")
    {
      selectNodes(map, {floor});
      groupSelectedNodes(map, "group");
      CHECK(collectDropObstacles(map).parts.empty());
    }

    SECTION("patches and models are solid")
    {
      const auto* patchNode = addNode(map, parentForNodes(map), createPatchNode());
      const auto& grid = patchNode->grid();
      const auto patchCornerCount = grid.quadRowCount() * grid.quadColumnCount() * 6;
      CHECK(collectDropObstacles(map).triangles.size() == patchCornerCount);

      const auto model = createBoxModel({{-8, -8, 0}, {8, 8, 64}});
      addEntity({{"classname", "prop"}})->setModel(&model);
      CHECK(collectDropObstacles(map).triangles.size() == patchCornerCount + 12);
    }
  }

  SECTION("simulateDrop")
  {
    auto* cube = addCuboid(vm::bbox3d{{0, 0, 100}, {32, 32, 132}});
    auto* outside = addCuboid(vm::bbox3d{{1024, 0, 0}, {1056, 32, 32}});
    selectNodes(map, {cube, outside});

    const auto frames = simulateDrop(map);

    // a fall from this height takes half a second
    CHECK(frames.size() > 25);
    CHECK(frames.size() < 60);
    CHECK(frames.back()[0] == vm::translation_matrix(vm::vec3d{0, 0, -100}));

    // an object that finds no ground doesn't move at all
    CHECK(std::ranges::all_of(
      frames, [](const auto& frame) { return frame[1] == vm::mat4x4d::identity(); }));

    CHECK(cube->logicalBounds().min.z() == 100.0);
  }

  SECTION("dropSelection")
  {
    SECTION("each brush lands exactly on the floor, and one undo restores them")
    {
      auto* brush1 = addCuboid(vm::bbox3d{{0, 0, 100}, {32, 32, 132}});
      auto* brush2 = addCuboid(vm::bbox3d{{64, 0, 200}, {80, 16, 216}});
      selectNodes(map, {brush1, brush2});

      CHECK(dropSelection(map));
      CHECK(brush1->logicalBounds() == vm::bbox3d{{0, 0, 0}, {32, 32, 32}});
      CHECK(brush2->logicalBounds() == vm::bbox3d{{64, 0, 0}, {80, 16, 16}});

      map.undoCommand();
      CHECK(brush1->logicalBounds() == vm::bbox3d{{0, 0, 100}, {32, 32, 132}});
      CHECK(brush2->logicalBounds() == vm::bbox3d{{64, 0, 200}, {80, 16, 216}});
    }

    SECTION("nothing changes if the object is already on the floor or finds none")
    {
      auto* onFloor = addCuboid(vm::bbox3d{{0, 0, 0}, {32, 32, 32}});
      auto* outside = addCuboid(vm::bbox3d{{1024, 0, 0}, {1056, 32, 32}});
      selectNodes(map, {onFloor, outside});
      const auto previousCommand = *map.undoCommandName();

      CHECK(!dropSelection(map));
      CHECK(*map.undoCommandName() == previousCommand);
    }

    SECTION("groups and brush entities fall as one object")
    {
      // the arm would fall next to the post if it was loose
      auto* post = addCuboid(vm::bbox3d{{-16, -16, 100}, {16, 16, 228}});
      auto* arm = addCuboid(vm::bbox3d{{16, -4, 200}, {32, 4, 208}});
      selectNodes(map, {post, arm});

      SECTION("group")
      {
        groupSelectedNodes(map, "group");
      }
      SECTION("brush entity")
      {
        auto* entityNode = addEntity({{"classname", "func_wall"}});
        reparentNodes(map, {{entityNode, {post, arm}}});
        selectNodes(map, {post, arm});
      }

      CHECK(dropSelection(map));
      CHECK(map.selectionBounds() == vm::bbox3d{{-16, -16, 0}, {32, 16, 128}});
    }

    SECTION("linked groups fall independently")
    {
      auto* brushNode = addCuboid(vm::bbox3d{{0, 0, 100}, {32, 32, 132}});
      selectNodes(map, {brushNode});
      groupSelectedNodes(map, "group");
      const auto* duplicate = createLinkedDuplicate(map);
      translateSelection(map, {64, 0, 0});

      CHECK(dropSelection(map));
      CHECK(map.selectionBounds() == vm::bbox3d{{64, 0, 0}, {96, 32, 32}});
      CHECK(duplicate->logicalBounds() == vm::bbox3d{{0, 0, 100}, {32, 32, 132}});
    }

    SECTION("entities")
    {
      // when it falls onto this edge, anything that can tip over does
      addCuboid(vm::bbox3d{{4, -64, 0}, {64, 64, 32}});
      const auto model = createBoxModel({{-8, -8, 0}, {8, 8, 64}});

      SECTION("a prop tips over if it can store the rotation")
      {
        auto* prop =
          addEntity({{"classname", "prop"}, {"origin", "0 0 100"}, {"angles", "0 0 0"}});
        prop->setModel(&model);
        selectNodes(map, {prop});

        CHECK(dropSelection(map));
        CHECK(*prop->entity().property("angles") != "0 0 0");

        // the origin isn't in the center of the model, but the model still lies on the
        // floor
        prop->setModel(&model);
        CHECK(prop->modelBounds().max.z() < 60.0);
        CHECK_THAT(prop->modelBounds().min.z(), WithinAbs(0.0, 1.0));
      }

      SECTION("other entities keep their angle")
      {
        auto* monster =
          addEntity({{"classname", "monster"}, {"origin", "0 0 100"}, {"angle", "90"}});
        SECTION("without a model") {}
        SECTION("with a model")
        {
          monster->setModel(&model);
        }
        selectNodes(map, {monster});

        CHECK(dropSelection(map));
        CHECK(*monster->entity().property("angle") == "90");
        CHECK(monster->entity().origin() == vm::vec3d{0, 0, 56});
      }
    }

    SECTION("can be repeated")
    {
      auto* brushNode = addCuboid(vm::bbox3d{{0, 0, 0}, {32, 32, 32}});
      selectNodes(map, {brushNode});
      map.clearRepeatableCommands();

      duplicateSelectedNodes(map);
      translateSelection(map, {0, 0, 64});
      CHECK(dropSelection(map));
      CHECK(map.selectionBounds()->min.z() == 32.0);

      map.repeatCommands();
      CHECK(map.selectionBounds()->min.z() == 64.0);
    }
  }
}

} // namespace tb::mdl
