/*
 Copyright (C) 2025 Kristian Duske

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

#include "Observer.h"
#include "PreferenceOverride.h"
#include "mdl/BrushBuilder.h"
#include "mdl/BrushNode.h"
#include "mdl/CatchConfig.h"
#include "mdl/CircleShape.h"
#include "mdl/GroupNode.h"
#include "mdl/LayerNode.h"
#include "mdl/Map.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/WorldNode.h"
#include "prefs/Preferences.h"
#include "ui/DrawShapeToolExtensions.h"
#include "ui/DrawShapeToolParameters.h"
#include "ui/MapDocument.h"
#include "ui/MapDocumentFixture.h"

#include "kd/ranges/fold.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

namespace tb::ui
{

TEST_CASE("DrawShapeToolCuboidExtension")
{
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto extension = DrawShapeToolCuboidExtension{document};
  auto parameters = DrawShapeToolParameters{};

  SECTION("createBrushes")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -64}, {64, 64, 64}};
    const auto result = extension.createBrushes(bounds, parameters);
    REQUIRE(result.is_success());
    REQUIRE(result.value().size() == 1);
    const auto& brush = result.value()[0];
    REQUIRE(brush.faceCount() == 6); // Cuboid has 6 faces
  }
}

TEST_CASE("DrawShapeToolCylinderExtension")
{
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto extension = DrawShapeToolCylinderExtension{document};
  auto parameters = DrawShapeToolParameters{};

  SECTION("Create solid cylinder with default circle shape")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -128}, {64, 64, 128}};
    parameters.setCircleShape(mdl::EdgeAlignedCircle{8});
    const auto result = extension.createBrushes(bounds, parameters);
    REQUIRE(result.is_success());
    REQUIRE(result.value().size() == 1);
    const auto& brush = result.value()[0];
    // Cylinder with 8-sided circle has 8 + 2 faces (8 sides + top + bottom)
    REQUIRE(brush.faceCount() == 10);
  }

  SECTION("Create solid cylinder with different face counts")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -128}, {64, 64, 128}};

    SECTION("6-sided circle")
    {
      parameters.setCircleShape(mdl::EdgeAlignedCircle{6});
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
      REQUIRE(result.value()[0].faceCount() == 8); // 6 sides + 2
    }

    SECTION("12-sided circle")
    {
      parameters.setCircleShape(mdl::EdgeAlignedCircle{12});
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
      REQUIRE(result.value()[0].faceCount() == 14); // 12 sides + 2
    }
  }

  SECTION("Create hollow cylinder")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -128}, {64, 64, 128}};
    parameters.setCircleShape(mdl::EdgeAlignedCircle{8});
    parameters.setHollow(true);
    parameters.setThickness(16.0);
    const auto result = extension.createBrushes(bounds, parameters);
    REQUIRE(result.is_success());
    // Hollow cylinder creates multiple brushes (one per side)
    REQUIRE(result.value().size() > 1);
  }

  SECTION("Create hollow cylinder with different thicknesses")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -128}, {64, 64, 128}};
    parameters.setCircleShape(mdl::EdgeAlignedCircle{8});
    parameters.setHollow(true);

    SECTION("Thin wall")
    {
      parameters.setThickness(4.0);
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
    }

    SECTION("Thick wall")
    {
      parameters.setThickness(32.0);
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
    }
  }

  SECTION("Create cylinder with different axes")
  {
    SECTION("Z axis")
    {
      parameters.setAxis(vm::axis::z);
      const auto bounds = vm::bbox3d{{-64, -64, -128}, {64, 64, 128}};
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
    }

    SECTION("X axis")
    {
      parameters.setAxis(vm::axis::x);
      const auto bounds = vm::bbox3d{{-128, -64, -64}, {128, 64, 64}};
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
    }

    SECTION("Y axis")
    {
      parameters.setAxis(vm::axis::y);
      const auto bounds = vm::bbox3d{{-64, -128, -64}, {64, 128, 64}};
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
    }
  }
}

TEST_CASE("DrawShapeToolConeExtension")
{
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto extension = DrawShapeToolConeExtension{document};
  auto parameters = DrawShapeToolParameters{};

  SECTION("Create solid cone with default circle shape")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -128}, {64, 64, 128}};
    parameters.setCircleShape(mdl::EdgeAlignedCircle{8});
    const auto result = extension.createBrushes(bounds, parameters);
    REQUIRE(result.is_success());
    REQUIRE(result.value().size() == 1);
    const auto& brush = result.value()[0];
    // Cone with 8-sided base has 8 + 1 faces (8 sides + bottom)
    REQUIRE(brush.faceCount() == 9);
  }

  SECTION("Create cone with different face counts")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -128}, {64, 64, 128}};

    SECTION("4-sided cone")
    {
      parameters.setCircleShape(mdl::EdgeAlignedCircle{4});
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
      REQUIRE(result.value()[0].faceCount() == 5); // 4 sides + 1
    }

    SECTION("16-sided cone")
    {
      parameters.setCircleShape(mdl::EdgeAlignedCircle{16});
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
      REQUIRE(result.value()[0].faceCount() == 17); // 16 sides + 1
    }
  }

  SECTION("Create cone with different axes")
  {
    parameters.setCircleShape(mdl::EdgeAlignedCircle{8});

    SECTION("Z axis")
    {
      parameters.setAxis(vm::axis::z);
      const auto bounds = vm::bbox3d{{-64, -64, -128}, {64, 64, 128}};
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
    }

    SECTION("X axis")
    {
      parameters.setAxis(vm::axis::x);
      const auto bounds = vm::bbox3d{{-128, -64, -64}, {128, 64, 64}};
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
    }
  }

  SECTION("Create hollow cone")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -128}, {64, 64, 128}};
    parameters.setCircleShape(mdl::EdgeAlignedCircle{8});
    parameters.setHollow(true);
    parameters.setThickness(16.0);
    const auto result = extension.createBrushes(bounds, parameters);
    REQUIRE(result.is_success());
    REQUIRE(result.value().size() == 1);
  }
}

TEST_CASE("DrawShapeToolIcoSphereExtension")
{
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto extension = DrawShapeToolIcoSphereExtension{document};
  auto parameters = DrawShapeToolParameters{};

  SECTION("Create icosphere with default accuracy")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -64}, {64, 64, 64}};
    parameters.setAccuracy(1);
    const auto result = extension.createBrushes(bounds, parameters);
    REQUIRE(result.is_success());
    REQUIRE(result.value().size() == 1);
    REQUIRE(result.value()[0].faceCount() > 0);
  }

  SECTION("Create hollow icosphere")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -64}, {64, 64, 64}};
    parameters.setAccuracy(1);
    parameters.setHollow(true);
    parameters.setThickness(16.0);
    const auto result = extension.createBrushes(bounds, parameters);
    REQUIRE(result.is_success());
    REQUIRE(result.value().size() == 1);
  }
}

TEST_CASE("DrawShapeToolUvSphereExtension")
{
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto extension = DrawShapeToolUvSphereExtension{document};
  auto parameters = DrawShapeToolParameters{};

  SECTION("Create uvsphere with default ring count")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -64}, {64, 64, 64}};
    parameters.setNumRings(8);
    parameters.setCircleShape(mdl::EdgeAlignedCircle{8});
    const auto result = extension.createBrushes(bounds, parameters);
    REQUIRE(result.is_success());
    REQUIRE(result.value().size() == 1);
  }

  SECTION("Create uvsphere with different ring counts")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -64}, {64, 64, 64}};
    parameters.setCircleShape(mdl::EdgeAlignedCircle{8});

    SECTION("4 rings")
    {
      parameters.setNumRings(4);
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
    }

    SECTION("8 rings")
    {
      parameters.setNumRings(8);
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
    }
  }

  SECTION("Create uvsphere with different circle shapes")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -64}, {64, 64, 64}};
    parameters.setNumRings(8);

    SECTION("6-sided circle")
    {
      parameters.setCircleShape(mdl::EdgeAlignedCircle{6});
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
    }

    SECTION("8-sided circle")
    {
      parameters.setCircleShape(mdl::EdgeAlignedCircle{8});
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
    }
  }

  SECTION("Create hollow uvsphere")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -64}, {64, 64, 64}};
    parameters.setNumRings(8);
    parameters.setCircleShape(mdl::EdgeAlignedCircle{8});
    parameters.setHollow(true);
    parameters.setThickness(16.0);
    const auto result = extension.createBrushes(bounds, parameters);
    REQUIRE(result.is_success());
    REQUIRE(result.value().size() == 1);
  }

  SECTION("Create uvsphere with different axes")
  {
    parameters.setNumRings(8);
    parameters.setCircleShape(mdl::EdgeAlignedCircle{8});

    SECTION("Z axis")
    {
      parameters.setAxis(vm::axis::z);
      const auto bounds = vm::bbox3d{{-64, -64, -64}, {64, 64, 64}};
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
    }

    SECTION("X axis")
    {
      parameters.setAxis(vm::axis::x);
      const auto bounds = vm::bbox3d{{-64, -64, -64}, {64, 64, 64}};
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
    }
  }
}

TEST_CASE("DrawShapeToolStairsExtension")
{
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto extension = DrawShapeToolStairsExtension{document};
  auto parameters = DrawShapeToolParameters{};

  SECTION("Create stairs with default step height")
  {
    const auto bounds = vm::bbox3d{{-64, -64, 0}, {64, 64, 128}};
    parameters.setStepHeight(16.0);
    const auto result = extension.createBrushes(bounds, parameters);
    REQUIRE(result.is_success());
    // Stairs create multiple brushes (one per step)
    REQUIRE(result.value().size() > 1);
  }

  SECTION("Create stairs with different step heights")
  {
    const auto bounds = vm::bbox3d{{-64, -64, 0}, {64, 64, 128}};

    SECTION("8 unit steps")
    {
      parameters.setStepHeight(8.0);
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
      const auto numSteps = result.value().size();
      REQUIRE(numSteps > 0);
    }

    SECTION("32 unit steps")
    {
      parameters.setStepHeight(32.0);
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
      const auto numSteps = result.value().size();
      REQUIRE(numSteps > 0);
    }
  }

  SECTION("Create stairs with different bounds")
  {
    parameters.setStepHeight(16.0);

    SECTION("Tall stairs")
    {
      const auto bounds = vm::bbox3d{{-64, -64, 0}, {64, 64, 256}};
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
      // More height means more steps
      const auto numSteps = result.value().size();
      REQUIRE(numSteps > 0);
    }

    SECTION("Short stairs")
    {
      const auto bounds = vm::bbox3d{{-64, -64, 0}, {64, 64, 32}};
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
      const auto numSteps = result.value().size();
      REQUIRE(numSteps > 0);
    }
  }

  SECTION("Create stairs with different axes")
  {
    parameters.setStepHeight(16.0);

    SECTION("+X direction")
    {
      parameters.setStairDirection(DrawShapeToolParameters::StairDirection::PosX);
      const auto bounds = vm::bbox3d{{-64, -64, 0}, {64, 64, 128}};
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
    }

    SECTION("-X direction")
    {
      parameters.setStairDirection(DrawShapeToolParameters::StairDirection::NegX);
      const auto bounds = vm::bbox3d{{0, -64, -64}, {128, 64, 64}};
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
    }

    SECTION("+Y direction")
    {
      parameters.setStairDirection(DrawShapeToolParameters::StairDirection::PosY);
      const auto bounds = vm::bbox3d{{-64, 0, -64}, {64, 128, 64}};
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
    }

    SECTION("-Y direction")
    {
      parameters.setStairDirection(DrawShapeToolParameters::StairDirection::NegY);
      const auto bounds = vm::bbox3d{{-64, 0, -64}, {64, 128, 64}};
      const auto result = extension.createBrushes(bounds, parameters);
      REQUIRE(result.is_success());
    }
  }
}

TEST_CASE("DrawShapeToolArchExtension")
{
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto extension = DrawShapeToolArchExtension{document};
  auto parameters = DrawShapeToolParameters{};

  SECTION("createBrushes wires parameters to the brush builder")
  {
    const auto bounds = vm::bbox3d{{-128, -64, 0}, {128, 64, 64}};
    parameters.setAxis(vm::axis::y);
    parameters.setCircleShape(mdl::EdgeAlignedCircle{8});
    parameters.setThickness(16.0);

    extension.createBrushes(bounds, parameters)
      | kdl::transform([&](const auto& brushes) {
          CHECK(brushes.size() == 5u);

          CHECK(
            kdl::ranges::fold_left_first(
              brushes
                | std::views::transform([](const auto& brush) { return brush.bounds(); }),
              [](const auto& lhs, const auto& rhs) { return vm::merge(lhs, rhs); })
            == bounds);
        })
      | kdl::transform_error([](const auto& e) { FAIL(e); });
  }

  SECTION("createBrushes wires createSpandrel to the brush builder")
  {
    const auto bounds = vm::bbox3d{{-128, -64, 0}, {128, 64, 64}};
    parameters.setAxis(vm::axis::y);
    parameters.setCircleShape(mdl::EdgeAlignedCircle{8});
    parameters.setThickness(16.0);
    parameters.setCreateSpandrel(true);

    extension.createBrushes(bounds, parameters)
      | kdl::transform([&](const auto& brushes) { CHECK(brushes.size() == 7u); })
      | kdl::transform_error([](const auto& e) { FAIL(e); });
  }
}

TEST_CASE("DrawShapeToolRoofExtension")
{
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto extension = DrawShapeToolRoofExtension{document};
  auto parameters = DrawShapeToolParameters{};

  const auto bounds = vm::bbox3d{{-128, -96, 0}, {128, 96, 112}};
  const auto createBrushes = [&]() {
    return extension.createBrushes(bounds, parameters) | kdl::value();
  };

  SECTION("createBrushes creates a hollow gable roof by default")
  {
    CHECK(createBrushes().size() == 4u);
  }

  SECTION("createBrushes wires the parameters to the brush builder")
  {
    parameters.setHollowRoof(false);
    CHECK(createBrushes().size() == 1u);

    const auto hasVertex = [&](const vm::vec3d& position) {
      return createBrushes().front().hasVertex(position);
    };

    CHECK(hasVertex({128, 0, 112}));

    parameters.setRoofDirection(DrawShapeToolParameters::StairDirection::PosX);
    CHECK(hasVertex({0, 96, 112}));

    parameters.setRoofType(mdl::RoofType::Shed);
    CHECK(hasVertex({128, 96, 112}));

    parameters.setRoofDirection(DrawShapeToolParameters::StairDirection::NegX);
    CHECK(hasVertex({-128, 96, 112}));

    parameters.setRoofType(mdl::RoofType::Hip);
    CHECK(hasVertex({32, 0, 112}));
  }

  SECTION("Applying the parameters to a roof that was added to walls keeps it as it is")
  {
    const auto type = GENERATE(from_range(mdl::RoofTypes));
    const auto isHollow = GENERATE(true, false);
    CAPTURE(type, isHollow);

    // two blocks that form an L
    auto& map = document.map();
    const auto builder =
      mdl::BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
    auto blocks = std::vector<mdl::Node*>{};
    for (const auto& blockBounds :
         {vm::bbox3d{{0, 0, 0}, {256, 96, 128}}, vm::bbox3d{{0, 0, 0}, {96, 256, 128}}})
    {
      blocks.push_back(
        mdl::addNode(
          map,
          mdl::parentForNodes(map),
          std::make_unique<mdl::BrushNode>(
            builder.createCuboid(blockBounds, "wall") | kdl::value())));
    }
    mdl::selectNodes(map, blocks);

    parameters.setRoofType(type);
    parameters.setHollowRoof(isHollow);
    parameters.setRoofOverhang(16.0);
    REQUIRE(RoofAdder{document, parameters}.addRoof());

    auto roofVertices = std::vector<vm::vec3d>{};
    for (const auto* brushNode : map.selection().allBrushes())
    {
      const auto positions = brushNode->brush().vertexPositions();
      roofVertices.insert(roofVertices.end(), positions.begin(), positions.end());
    }
    auto appliedVertices = std::vector<vm::vec3d>{};
    for (const auto& brush :
         extension.createBrushesForSelection(*map.selectionBounds(), parameters)
           | kdl::value())
    {
      const auto positions = brush.vertexPositions();
      appliedVertices.insert(appliedVertices.end(), positions.begin(), positions.end());
    }

    const auto isPartOf = [](const auto& vertices) {
      return [&](const auto& vertex) {
        return std::ranges::any_of(vertices, [&](const auto& other) {
          return vm::distance(vertex, other) < 1e-6;
        });
      };
    };
    CHECK(roofVertices.size() == appliedVertices.size());
    CHECK(std::ranges::all_of(roofVertices, isPartOf(appliedVertices)));
    CHECK(std::ranges::all_of(appliedVertices, isPartOf(roofVertices)));
  }
}

TEST_CASE("RoofAdder")
{
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto& map = document.map();
  auto parameters = DrawShapeToolParameters{};
  auto roofAdder = RoofAdder{document, parameters};

  const auto builder = mdl::BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
  auto* block = mdl::addNode(
    map,
    mdl::parentForNodes(map),
    std::make_unique<mdl::BrushNode>(
      builder.createCuboid(vm::bbox3d{{-128, -96, 0}, {128, 96, 112}}, "material")
      | kdl::value()));
  mdl::selectNodes(map, {block});

  // a solid roof that rises along X, by 0.5 for each of the 128 units up to the ridge
  parameters.setRoofPitch(0.5);
  parameters.setHollowRoof(false);
  parameters.setRoofDirection(DrawShapeToolParameters::StairDirection::PosX);
  const auto roofHasVertex = [&](const vm::vec3d& position) {
    return map.selection().brushes.size() == 1u
           && map.selection().brushes.front()->brush().hasVertex(position);
  };
  const auto brushCount = [&]() { return map.worldNode().defaultLayer()->childCount(); };

  SECTION("addRoof")
  {
    SECTION("puts a roof with the parameters on the selected walls")
    {
      CHECK(roofAdder.addRoof());
      CHECK(roofHasVertex({0, 96, 112 + 64}));
    }

    SECTION("groups the roof if brushes that tools create are grouped")
    {
      const auto isGrouping = GENERATE(true, false);
      const auto grouping =
        PreferenceOverride{Preferences::GroupBrushesCreatedByTools, isGrouping};

      // a hollow roof consists of several brushes
      parameters.setHollowRoof(true);
      CHECK(roofAdder.addRoof());

      if (isGrouping)
      {
        REQUIRE(map.selection().groups.size() == 1u);
        CHECK(map.selection().groups.front()->group().name() == "Roof");
        CHECK(map.selection().brushes.empty());
      }
      else
      {
        CHECK(map.selection().groups.empty());
        CHECK(map.selection().brushes.size() > 1u);
      }
    }

    SECTION("replaces the roof that it added while that is selected")
    {
      REQUIRE(roofAdder.addRoof());
      CHECK(roofAdder.addRoof());
      CHECK(brushCount() == 2u);
      CHECK(roofHasVertex({0, 96, 112 + 64}));
    }

    SECTION("changes the roof that it added with the parameters while that is selected")
    {
      REQUIRE(roofAdder.addRoof());
      parameters.setRoofPitch(1.0);
      CHECK(brushCount() == 2u);
      CHECK(roofHasVertex({0, 96, 112 + 128}));

      map.undoCommand();
      CHECK(roofHasVertex({0, 96, 112 + 64}));
    }

    SECTION("leaves the roof that it added alone once anything else happened")
    {
      REQUIRE(roofAdder.addRoof());
      const auto roof = map.selection().nodes;
      mdl::deselectAll(map);
      mdl::selectNodes(map, roof);

      parameters.setRoofPitch(1.0);
      CHECK(roofHasVertex({0, 96, 112 + 64}));

      // so another roof goes on top of it
      CHECK(roofAdder.addRoof());
      CHECK(brushCount() == 3u);
    }
  }
}

TEST_CASE("DrawShapeToolRockExtension")
{
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto extension = DrawShapeToolRockExtension{document};
  auto parameters = DrawShapeToolParameters{};

  SECTION("createBrushes")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -64}, {64, 64, 64}};
    const auto result = extension.createBrushes(bounds, parameters);
    REQUIRE(result.is_success());
    REQUIRE(!result.value().empty());
  }

  SECTION("createBrushes exactly fills the given bounds")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -64}, {64, 64, 64}};

    extension.createBrushes(bounds, parameters)
      | kdl::transform([&](const auto& brushes) {
          CHECK(
            kdl::ranges::fold_left_first(
              brushes
                | std::views::transform([](const auto& brush) { return brush.bounds(); }),
              [](const auto& lhs, const auto& rhs) { return vm::merge(lhs, rhs); })
            == bounds);
        })
      | kdl::transform_error([](const auto& e) { FAIL(e); });
  }

  SECTION("Create different rock types")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -64}, {64, 64, 64}};
    const auto rockType = GENERATE(from_range(mdl::RockTypes));

    parameters.setRockType(rockType);
    const auto result = extension.createBrushes(bounds, parameters);
    REQUIRE(result.is_success());
    REQUIRE(!result.value().empty());
  }

  SECTION("createBrushes wires the seed to the brush builder")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -64}, {64, 64, 64}};

    parameters.setRockSeed(1);
    const auto result1 = extension.createBrushes(bounds, parameters);
    REQUIRE(result1.is_success());

    parameters.setRockSeed(2);
    const auto result2 = extension.createBrushes(bounds, parameters);
    REQUIRE(result2.is_success());

    CHECK(result1.value()[0].vertexPositions() != result2.value()[0].vertexPositions());
  }

  SECTION("createBrushes wires the detail to the brush builder")
  {
    const auto bounds = vm::bbox3d{{-64, -64, -64}, {64, 64, 64}};
    parameters.setRockType(mdl::RockType::Boulder);

    parameters.setRockDetail(0.0);
    const auto result1 = extension.createBrushes(bounds, parameters);
    REQUIRE(result1.is_success());

    parameters.setRockDetail(1.0);
    const auto result2 = extension.createBrushes(bounds, parameters);
    REQUIRE(result2.is_success());

    CHECK(result1.value()[0].faceCount() != result2.value()[0].faceCount());
  }

  SECTION("brushesWereCreated")
  {
    parameters.setRockSeed(7);

    SECTION("increments the seed if enabled")
    {
      parameters.setIncrementRockSeed(true);

      extension.brushesWereCreated(parameters);
      CHECK(parameters.rockSeed() == 8);
    }

    SECTION("does not change the seed if disabled")
    {
      parameters.setIncrementRockSeed(false);

      extension.brushesWereCreated(parameters);
      CHECK(parameters.rockSeed() == 7);
    }

    SECTION("wraps around after the largest seed")
    {
      parameters.setIncrementRockSeed(true);
      parameters.setRockSeed(DrawShapeToolParameters::MaxRockSeed);

      extension.brushesWereCreated(parameters);
      CHECK(parameters.rockSeed() == 0);
    }
  }
}

TEST_CASE("DrawShapeToolParameters")
{
  auto parameters = DrawShapeToolParameters{};

  SECTION("Default values")
  {
    REQUIRE(parameters.axis() == vm::axis::z);
    REQUIRE(parameters.hollow() == false);
    REQUIRE(parameters.thickness() == 16.0);
    REQUIRE(parameters.createSpandrel() == false);
    REQUIRE(parameters.numRings() == 8);
    REQUIRE(parameters.accuracy() == 1);
    REQUIRE(parameters.stepHeight() == 16.0);
    REQUIRE(parameters.stairDirection() == DrawShapeToolParameters::StairDirection::PosX);
    REQUIRE(parameters.roofType() == mdl::RoofType::Gable);
    REQUIRE(parameters.roofDirection() == std::nullopt);
    REQUIRE(parameters.hollowRoof() == true);
    REQUIRE(parameters.roofPitch() == 1.0);
    REQUIRE(parameters.rockType() == mdl::RockType::Boulder);
    REQUIRE(parameters.rockDetail() == 0.5);
    REQUIRE(parameters.rockSeed() == 0);
    REQUIRE(parameters.incrementRockSeed() == false);
  }

  SECTION("Axis modifications")
  {
    auto parametersDidChange = Observer<>{parameters.parametersDidChangeNotifier};

    parameters.setAxis(vm::axis::z);
    CHECK(parametersDidChange.notifications.empty());

    parameters.setAxis(vm::axis::x);
    REQUIRE(parameters.axis() == vm::axis::x);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setAxis(vm::axis::x);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setAxis(vm::axis::y);
    REQUIRE(parameters.axis() == vm::axis::y);
    CHECK(parametersDidChange.notifications.size() == 2u);
  }

  SECTION("Hollow modifications")
  {
    auto parametersDidChange = Observer<>{parameters.parametersDidChangeNotifier};

    REQUIRE(parameters.hollow() == false);

    parameters.setHollow(false);
    CHECK(parametersDidChange.notifications.empty());

    parameters.setHollow(true);
    REQUIRE(parameters.hollow() == true);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setHollow(true);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setHollow(false);
    REQUIRE(parameters.hollow() == false);
    CHECK(parametersDidChange.notifications.size() == 2u);
  }

  SECTION("Thickness modifications")
  {
    auto parametersDidChange = Observer<>{parameters.parametersDidChangeNotifier};

    parameters.setThickness(16.0);
    CHECK(parametersDidChange.notifications.empty());

    parameters.setThickness(32.0);
    REQUIRE(parameters.thickness() == 32.0);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setThickness(32.0);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setThickness(8.0);
    REQUIRE(parameters.thickness() == 8.0);
    CHECK(parametersDidChange.notifications.size() == 2u);
  }

  SECTION("CreateSpandrel modifications")
  {
    auto parametersDidChange = Observer<>{parameters.parametersDidChangeNotifier};

    REQUIRE(parameters.createSpandrel() == false);

    parameters.setCreateSpandrel(false);
    CHECK(parametersDidChange.notifications.empty());

    parameters.setCreateSpandrel(true);
    REQUIRE(parameters.createSpandrel() == true);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setCreateSpandrel(true);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setCreateSpandrel(false);
    REQUIRE(parameters.createSpandrel() == false);
    CHECK(parametersDidChange.notifications.size() == 2u);
  }

  SECTION("NumRings modifications")
  {
    auto parametersDidChange = Observer<>{parameters.parametersDidChangeNotifier};

    parameters.setNumRings(8);
    CHECK(parametersDidChange.notifications.empty());

    parameters.setNumRings(16);
    REQUIRE(parameters.numRings() == 16);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setNumRings(16);
    CHECK(parametersDidChange.notifications.size() == 1u);
  }

  SECTION("Accuracy modifications")
  {
    auto parametersDidChange = Observer<>{parameters.parametersDidChangeNotifier};

    parameters.setAccuracy(1);
    CHECK(parametersDidChange.notifications.empty());

    parameters.setAccuracy(2);
    REQUIRE(parameters.accuracy() == 2);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setAccuracy(2);
    CHECK(parametersDidChange.notifications.size() == 1u);
  }

  SECTION("StepHeight modifications")
  {
    auto parametersDidChange = Observer<>{parameters.parametersDidChangeNotifier};

    parameters.setStepHeight(16.0);
    CHECK(parametersDidChange.notifications.empty());

    parameters.setStepHeight(8.0);
    REQUIRE(parameters.stepHeight() == 8.0);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setStepHeight(8.0);
    CHECK(parametersDidChange.notifications.size() == 1u);
  }

  SECTION("StairDirection modifications")
  {
    auto parametersDidChange = Observer<>{parameters.parametersDidChangeNotifier};

    parameters.setStairDirection(DrawShapeToolParameters::StairDirection::PosX);
    CHECK(parametersDidChange.notifications.empty());

    parameters.setStairDirection(DrawShapeToolParameters::StairDirection::NegX);
    REQUIRE(parameters.stairDirection() == DrawShapeToolParameters::StairDirection::NegX);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setStairDirection(DrawShapeToolParameters::StairDirection::NegX);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setStairDirection(DrawShapeToolParameters::StairDirection::PosY);
    REQUIRE(parameters.stairDirection() == DrawShapeToolParameters::StairDirection::PosY);
    CHECK(parametersDidChange.notifications.size() == 2u);
  }

  SECTION("CircleShape modifications")
  {
    auto parametersDidChange = Observer<>{parameters.parametersDidChangeNotifier};

    const auto defaultShape = parameters.circleShape();
    parameters.setCircleShape(defaultShape);
    CHECK(parametersDidChange.notifications.empty());

    parameters.setCircleShape(mdl::EdgeAlignedCircle{12});
    const auto& shape = parameters.circleShape();
    // Verify the circle shape was set (exact comparison depends on CircleShape
    // implementation)
    REQUIRE(std::holds_alternative<mdl::EdgeAlignedCircle>(shape));
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setCircleShape(mdl::EdgeAlignedCircle{12});
    CHECK(parametersDidChange.notifications.size() == 1u);
  }

  SECTION("RoofType modifications")
  {
    auto parametersDidChange = Observer<>{parameters.parametersDidChangeNotifier};

    parameters.setRoofType(mdl::RoofType::Gable);
    CHECK(parametersDidChange.notifications.empty());

    parameters.setRoofType(mdl::RoofType::Hip);
    CHECK(parameters.roofType() == mdl::RoofType::Hip);
    CHECK(parametersDidChange.notifications.size() == 1u);
  }

  SECTION("RoofDirection modifications")
  {
    auto parametersDidChange = Observer<>{parameters.parametersDidChangeNotifier};

    parameters.setRoofDirection(std::nullopt);
    CHECK(parametersDidChange.notifications.empty());

    parameters.setRoofDirection(DrawShapeToolParameters::StairDirection::NegY);
    CHECK(parameters.roofDirection() == DrawShapeToolParameters::StairDirection::NegY);
    CHECK(parametersDidChange.notifications.size() == 1u);
  }

  SECTION("HollowRoof modifications")
  {
    auto parametersDidChange = Observer<>{parameters.parametersDidChangeNotifier};

    parameters.setHollowRoof(true);
    CHECK(parametersDidChange.notifications.empty());

    parameters.setHollowRoof(false);
    CHECK(parameters.hollowRoof() == false);
    CHECK(parametersDidChange.notifications.size() == 1u);
  }

  SECTION("RoofPitch modifications")
  {
    auto parametersDidChange = Observer<>{parameters.parametersDidChangeNotifier};

    parameters.setRoofPitch(1.0);
    CHECK(parametersDidChange.notifications.empty());

    parameters.setRoofPitch(0.5);
    CHECK(parameters.roofPitch() == 0.5);
    CHECK(parametersDidChange.notifications.size() == 1u);
  }

  SECTION("RockType modifications")
  {
    auto parametersDidChange = Observer<>{parameters.parametersDidChangeNotifier};

    parameters.setRockType(mdl::RockType::Boulder);
    CHECK(parametersDidChange.notifications.empty());

    parameters.setRockType(mdl::RockType::Strata);
    REQUIRE(parameters.rockType() == mdl::RockType::Strata);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setRockType(mdl::RockType::Strata);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setRockType(mdl::RockType::Cluster);
    REQUIRE(parameters.rockType() == mdl::RockType::Cluster);
    CHECK(parametersDidChange.notifications.size() == 2u);
  }

  SECTION("RockDetail modifications")
  {
    auto parametersDidChange = Observer<>{parameters.parametersDidChangeNotifier};

    parameters.setRockDetail(0.5);
    CHECK(parametersDidChange.notifications.empty());

    parameters.setRockDetail(1.0);
    REQUIRE(parameters.rockDetail() == 1.0);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setRockDetail(1.0);
    CHECK(parametersDidChange.notifications.size() == 1u);
  }

  SECTION("RockSeed modifications")
  {
    auto parametersDidChange = Observer<>{parameters.parametersDidChangeNotifier};

    parameters.setRockSeed(0);
    CHECK(parametersDidChange.notifications.empty());

    parameters.setRockSeed(DrawShapeToolParameters::MaxRockSeed);
    REQUIRE(parameters.rockSeed() == DrawShapeToolParameters::MaxRockSeed);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setRockSeed(DrawShapeToolParameters::MaxRockSeed);
    CHECK(parametersDidChange.notifications.size() == 1u);
  }

  SECTION("IncrementRockSeed modifications")
  {
    auto parametersDidChange = Observer<>{parameters.parametersDidChangeNotifier};

    REQUIRE(parameters.incrementRockSeed() == false);

    parameters.setIncrementRockSeed(false);
    CHECK(parametersDidChange.notifications.empty());

    parameters.setIncrementRockSeed(true);
    REQUIRE(parameters.incrementRockSeed() == true);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setIncrementRockSeed(true);
    CHECK(parametersDidChange.notifications.size() == 1u);

    parameters.setIncrementRockSeed(false);
    REQUIRE(parameters.incrementRockSeed() == false);
    CHECK(parametersDidChange.notifications.size() == 2u);
  }
}

} // namespace tb::ui
