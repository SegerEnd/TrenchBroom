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
#include "mdl/BrushBuilder.h"
#include "mdl/BrushNode.h"
#include "mdl/CatchConfig.h"
#include "mdl/Entity.h"
#include "mdl/EntityModel.h"
#include "mdl/EntityModelDataResource.h"
#include "mdl/EntityNode.h"
#include "mdl/LayerNode.h"
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/Map_Drop.h"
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
#include "vm/vec.h"

#include <memory>
#include <string>

#include <catch2/catch_test_macros.hpp>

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
}

} // namespace tb::mdl
