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


#include "PreferenceOverride.h"
#include "mdl/Brush.h"
#include "mdl/BrushBuilder.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushNode.h"
#include "mdl/CatchConfig.h"
#include "mdl/Entity.h"
#include "mdl/EntityNode.h"
#include "mdl/GroupNode.h"
#include "mdl/LayerNode.h"
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/Map_Assets.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/Tag.h"
#include "mdl/TagAttribute.h"
#include "mdl/TagMatcher.h"
#include "mdl/WorldNode.h"
#include "prefs/Preferences.h"
#include "ui/MapDocument.h"
#include "ui/MapDocumentFixture.h"
#include "ui/ShatterTool.h"

#include "kd/ranges/contains.h"
#include "kd/result.h"

#include "vm/bbox.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::ui
{

TEST_CASE("ShatterTool")
{
  auto fixtureConfig = mdl::MapFixtureConfig{};
  fixtureConfig.gameInfo.gameConfig.smartTags = {mdl::SmartTag{
    "liquid",
    {mdl::TagAttributes::Transparency},
    std::make_unique<mdl::MaterialNameTagMatcher>("water")}};
  fixtureConfig.gameInfo.gameConfig.faceAttribsConfig.defaultUvAttributes.scale = {
    0.5f, 0.5f};

  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create(std::move(fixtureConfig));
  auto& map = document.map();

  const auto addCuboid =
    [&](const vm::bbox3d& bounds, const std::string& materialName = "material") {
      const auto builder =
        mdl::BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
      return addNode(
        map,
        parentForNodes(map),
        std::make_unique<mdl::BrushNode>(
          builder.createCuboid(bounds, materialName) | kdl::value()));
    };

  auto* floor = addCuboid({{-512, -512, -16}, {512, 512, 0}});
  auto* cube = addCuboid({{-32, -32, 64}, {32, 32, 128}});
  const auto originalBrush = cube->brush();
  const auto* layer = map.worldNode().defaultLayer();

  auto tool = ShatterTool{document};

  SECTION("activation requires selected brushes")
  {
    CHECK(!tool.activate());
    selectNodes(map, {cube});
    CHECK(tool.activate());
  }

  SECTION("with a selected brush")
  {
    selectNodes(map, {cube});
    REQUIRE(tool.activate());
    tool.setParameters({8, 0, 100.0});

    SECTION("commit replaces the brush with its pieces in one undo step")
    {
      const auto groupPieces =
        PreferenceOverride{Preferences::GroupBrushesCreatedByTools, false};
      map.setCurrentMaterialName("rock");
      tool.setImpact(std::nullopt);
      tool.commit();

      CHECK(layer->childCount() == 9);
      CHECK(map.selection().brushes.size() == 8);

      // the cuts have the UV scale of the game
      const auto& faces = map.selection().brushes.front()->brush().faces();
      const auto cut = std::ranges::find(
        faces, map.currentMaterialName(), &mdl::BrushFace::materialName);
      REQUIRE(cut != faces.end());
      CHECK(cut->uvAttributes().scale == vm::vec2f{0.5f, 0.5f});

      map.undoCommand();
      REQUIRE(map.selection().brushes == std::vector{cube});
      CHECK(layer->childCount() == 2);
      CHECK(cube->brush() == originalBrush);
    }

    SECTION("without a current material, the cuts look like the largest face")
    {
      const auto groupPieces =
        PreferenceOverride{Preferences::GroupBrushesCreatedByTools, false};
      REQUIRE(map.currentMaterialName() == mdl::BrushFace::NoMaterialName);
      tool.commit();

      for (const auto* brushNode : map.selection().brushes)
      {
        for (const auto& face : brushNode->brush().faces())
        {
          CHECK(face.materialName() == "material");
          CHECK(face.uvAttributes().scale == vm::vec2f{1.0f, 1.0f});
        }
      }
    }

    SECTION("commit groups the pieces")
    {
      const auto groupPieces =
        PreferenceOverride{Preferences::GroupBrushesCreatedByTools, true};
      tool.commit();

      REQUIRE(map.selection().groups.size() == 1);
      CHECK(map.selection().groups.front()->childCount() == 8);
    }

    SECTION("commit keeps the pieces in the entity of the brush")
    {
      const auto groupPieces =
        PreferenceOverride{Preferences::GroupBrushesCreatedByTools, true};
      auto* entity = addNode(
        map,
        parentForNodes(map),
        std::make_unique<mdl::EntityNode>(mdl::Entity{{{"classname", "func_detail"}}}));
      reparentNodes(map, {{entity, {cube}}});
      selectNodes(map, {cube});
      tool.commit();

      CHECK(entity->childCount() == 8);
      CHECK(map.selection().brushes.size() == 8);
      CHECK(map.selection().groups.empty());
    }

    SECTION("commit keeps the pieces where they are in the current frame")
    {
      const auto groupPieces =
        PreferenceOverride{Preferences::GroupBrushesCreatedByTools, false};
      tool.drop();
      REQUIRE(tool.frameCount() > 10);

      const auto lastFrame = tool.frameCount() - 1;
      const auto frame = GENERATE_COPY(size_t(0), lastFrame);
      tool.setFrame(frame);
      tool.commit();

      const auto bounds = *map.selectionBounds();
      CHECK(bounds.min.z() > -1.0);
      CHECK((bounds.min.z() < 1.0) == (frame == lastFrame));
    }

    SECTION("a single piece falls without breaking")
    {
      const auto groupPieces =
        PreferenceOverride{Preferences::GroupBrushesCreatedByTools, false};
      tool.setParameters({1, 0, 0.0});
      tool.drop();
      tool.setFrame(tool.frameCount() - 1);
      tool.commit();

      REQUIRE(map.selection().brushes.size() == 1);
      CHECK(map.selection().brushes.front()->brush().faceCount() == 6);
      CHECK(map.selectionBounds()->max.z() < 65.0);
    }

    SECTION("pieces fall through brushes with a transparent tag")
    {
      const auto groupPieces =
        PreferenceOverride{Preferences::GroupBrushesCreatedByTools, false};
      addCuboid({{-512, -512, 0}, {512, 512, 48}}, "water");
      tool.drop();
      tool.setFrame(tool.frameCount() - 1);
      tool.commit();

      CHECK(map.selectionBounds()->min.z() < 1.0);
    }

    SECTION("reloading the assets restores the pieces")
    {
      tool.setImpact(vm::vec3d{32, 0, 96});
      tool.drop();
      reloadAssets(map);
      CHECK(tool.frameCount() == 0);
      CHECK(tool.impact() == vm::vec3d{32, 0, 96});

      tool.drop();
      CHECK(tool.frameCount() > 10);
    }

    SECTION("cancel undoes the fall first and then removes the impact")
    {
      tool.setImpact(vm::vec3d{32, 0, 96});
      tool.drop();

      CHECK(tool.cancel());
      CHECK(tool.frameCount() == 0);
      CHECK(tool.impact() != std::nullopt);

      CHECK(tool.cancel());
      CHECK(tool.impact() == std::nullopt);

      CHECK(!tool.cancel());
    }

    SECTION("a changed parameter undoes the fall")
    {
      tool.drop();
      tool.setParameters({8, 1, 100.0});
      CHECK(tool.frameCount() == 0);
    }

    SECTION("the tool follows the selection")
    {
      tool.setImpact(vm::vec3d{32, 0, 96});

      deselectAll(map);
      CHECK(tool.impact() == std::nullopt);

      tool.commit();
      CHECK(layer->childCount() == 2);

      selectNodes(map, {floor});
      tool.commit();
      CHECK(!kdl::ranges::contains(layer->children(), floor));
      CHECK(kdl::ranges::contains(layer->children(), cube));
    }
  }
}

} // namespace tb::ui
