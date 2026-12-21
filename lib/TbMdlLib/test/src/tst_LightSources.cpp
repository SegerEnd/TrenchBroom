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

#include "mdl/CatchConfig.h"
#include "mdl/Entity.h"
#include "mdl/EntityNode.h"
#include "mdl/Group.h"
#include "mdl/GroupNode.h"
#include "mdl/LayerNode.h"
#include "mdl/LightSources.h"
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/WorldNode.h"

#include "vm/approx.h"
#include "vm/vec.h"

#include <memory>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{

TEST_CASE("isLightEntity")
{
  SECTION("the light of Quake itself")
  {
    CHECK(isLightEntity(Entity{{{"classname", "light"}}}));
  }

  SECTION("the lights a game adds beside it")
  {
    CHECK(isLightEntity(Entity{{{"classname", "light_torch_small_walltorch"}}}));
    CHECK(isLightEntity(Entity{{{"classname", "light_fluoro"}}}));
    CHECK(isLightEntity(Entity{{{"classname", "light_environment"}}}));
  }

  SECTION("the compiler asks for no separator, so anything so named is a light to it")
  {
    // the compiler compares the first five characters and nothing else, so an entity
    // named like this really is lit as a light, however little it looks like one
    CHECK(isLightEntity(Entity{{{"classname", "lightning_gun"}}}));
  }

  SECTION("the classname is compared exactly, as the compiler compares it")
  {
    CHECK_FALSE(isLightEntity(Entity{{{"classname", "Light"}}}));
    CHECK_FALSE(isLightEntity(Entity{{{"classname", "LIGHT_FLUORO"}}}));
  }

  SECTION("an entity named for something else is not a light")
  {
    CHECK_FALSE(isLightEntity(Entity{{{"classname", "info_player_start"}}}));
    CHECK_FALSE(isLightEntity(Entity{{{"classname", "func_detail"}}}));
  }
}

TEST_CASE("lightColor")
{
  SECTION("a light which gives no color is left to the compiler to light white")
  {
    CHECK(lightColor(Entity{{{"classname", "light"}}}) == std::nullopt);
  }

  SECTION("bytes are brought into the range the renderers work in")
  {
    CHECK(
      lightColor(Entity{{{"classname", "light"}, {"_color", "255 128 0"}}})
      == vm::approx{vm::vec3f{1.0f, 128.0f / 255.0f, 0.0f}});
  }

  SECTION("factors are taken as they are")
  {
    CHECK(
      lightColor(Entity{{{"classname", "light"}, {"_color", "1 0.5 0"}}})
      == vm::approx{vm::vec3f{1.0f, 0.5f, 0.0f}});
  }

  SECTION("the compiler strips the leading underscore, so either spelling is read")
  {
    // @see setting_container::find_setting in ericw-tools
    CHECK(
      lightColor(Entity{{{"classname", "light"}, {"color", "255 0 0"}}})
      == vm::approx{vm::vec3f{1.0f, 0.0f, 0.0f}});
  }

  SECTION("a color which isn't three numbers is no color at all")
  {
    CHECK(
      lightColor(Entity{{{"classname", "light"}, {"_color", "red"}}}) == std::nullopt);
  }
}

TEST_CASE("collectLightSources")
{
  auto fixture = MapFixture{};
  auto& map = fixture.create(QuakeFixtureConfig);
  auto& world = map.worldNode();
  auto& layer = *world.defaultLayer();

  const auto addEntity = [](Node& parent, std::vector<EntityProperty> properties) {
    parent.addChild(std::make_unique<EntityNode>(Entity{std::move(properties)}));
  };

  SECTION("a map without lights")
  {
    const auto lightSources = collectLightSources(map);
    CHECK(lightSources.pointLights.empty());
    CHECK(lightSources.suns.empty());
    CHECK(lightSources.skyUpper.brightness == 0.0f);
    CHECK(lightSources.skyLower.brightness == 0.0f);
    CHECK(lightSources.minLight.brightness == 0.0f);
    CHECK(lightSources.rangeScale == 0.5f);
  }

  SECTION("the lighting of a Quake 2 map is not halved")
  {
    auto quake2Fixture = MapFixture{};
    const auto& quake2Map = quake2Fixture.create(Quake2FixtureConfig);
    CHECK(collectLightSources(quake2Map).rangeScale == 1.0f);
  }

  SECTION("worldspawn lights the whole map")
  {
    world.setEntity(Entity{{
      {"classname", "worldspawn"},
      {"_sunlight", "200"},
      {"_sunlight_mangle", "0 -90 0"},
      {"_sunlight2", "50"},
      {"_sunlight2_color", "255 0 0"},
      {"_sunlight3", "25"},
      {"light", "10"},
      {"_range", "0.75"},
    }});

    const auto lightSources = collectLightSources(map);
    REQUIRE(lightSources.suns.size() == 1);
    CHECK(lightSources.suns[0].brightness == 200.0f);
    CHECK(lightSources.suns[0].direction == vm::approx{vm::vec3f{0, 0, -1}});
    CHECK(lightSources.skyUpper.brightness == 50.0f);
    CHECK(lightSources.skyUpper.color == vm::approx{vm::vec3f{1, 0, 0}});
    CHECK(lightSources.skyLower.brightness == 25.0f);
    CHECK(lightSources.skyLower.color == vm::approx{vm::vec3f{1, 1, 1}});
    CHECK(lightSources.minLight.brightness == 10.0f);
    CHECK(lightSources.rangeScale == 0.75f);
  }

  SECTION("light entities")
  {
    world.setEntity(Entity{{
      {"classname", "worldspawn"},
      {"_dist", "2"},
      {"_anglescale", "0.25"},
    }});
    auto& group = layer.addChild(std::make_unique<GroupNode>(Group{"group"}));

    addEntity(
      layer, {{"classname", "info_null"}, {"targetname", "t"}, {"origin", "0 0 0"}});
    addEntity(
      group,
      {{"classname", "light_spot"},
       {"origin", "0 64 0"},
       {"light", "100"},
       {"target", "t"},
       {"angle", "40"},
       {"wait", "3"}});
    addEntity(layer, {{"classname", "light"}, {"light", "80"}, {"_sun", "1"}});
    addEntity(layer, {{"classname", "light"}, {"light", "70"}, {"_sunlight2", "1"}});
    addEntity(layer, {{"classname", "light"}, {"light", "60"}, {"_sunlight3", "1"}});
    addEntity(layer, {{"classname", "light"}, {"_nostaticlight", "1"}});
    addEntity(layer, {{"classname", "info_player_start"}});

    const auto lightSources = collectLightSources(map);
    REQUIRE(lightSources.pointLights.size() == 1);

    const auto& light = lightSources.pointLights[0];
    CHECK(light.position == vm::vec3f{0, 64, 0});
    CHECK(light.brightness == 100.0f);
    CHECK(light.wait == 6.0f);
    CHECK(light.angleScale == 0.25f);
    CHECK(light.direction == vm::approx{vm::vec3f{0, -1, 0}});
    CHECK(light.coneAngle == 40.0f);

    REQUIRE(lightSources.suns.size() == 1);
    CHECK(lightSources.suns[0].brightness == 80.0f);
    CHECK(lightSources.skyUpper.brightness == 70.0f);
    CHECK(lightSources.skyLower.brightness == 60.0f);
  }
}

} // namespace tb::mdl
