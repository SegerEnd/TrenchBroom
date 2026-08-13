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
#include "mdl/LightSources.h"

#include "vm/approx.h"
#include "vm/vec.h"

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
    CHECK(lightColor(Entity{{{"classname", "light"}, {"_color", "red"}}}) == std::nullopt);
  }
}

} // namespace tb::mdl
