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
#include "mdl/SkyBox.h"

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{

TEST_CASE("isSkyMaterial")
{
  SECTION("materials which show the sky")
  {
    // Quake names its sky textures with a "sky" prefix, Half-Life names it "SKY", and
    // Quake 2 puts it in a directory of its own
    CHECK(isSkyMaterial("sky"));
    CHECK(isSkyMaterial("SKY"));
    CHECK(isSkyMaterial("sky1"));
    CHECK(isSkyMaterial("sky4"));
    CHECK(isSkyMaterial("special/sky"));
    CHECK(isSkyMaterial("e1u1/sky1"));
    CHECK(isSkyMaterial("textures\\special\\Sky"));
  }

  SECTION("materials which don't")
  {
    CHECK_FALSE(isSkyMaterial(""));
    CHECK_FALSE(isSkyMaterial("base/BRCK07"));
    CHECK_FALSE(isSkyMaterial("prototype/dev"));
    CHECK_FALSE(isSkyMaterial("special/trigger"));

    // only the last part of the path names the material
    CHECK_FALSE(isSkyMaterial("sky/wall"));
  }

  SECTION("the prefix is matched the way the engines match it")
  {
    // Quake matches any texture whose name starts with "sky", so a material named after
    // something else that happens to start the same way shows the sky there too
    CHECK(isSkyMaterial("skyscraper"));
  }
}

} // namespace tb::mdl
