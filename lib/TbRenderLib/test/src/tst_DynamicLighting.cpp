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

#include "mdl/LightSources.h"
#include "render/DynamicLighting.h"

#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

namespace tb::render
{
namespace
{

mdl::PointLight makeLight(
  const vm::vec3f& position,
  const float brightness,
  const mdl::LightAttenuation attenuation = mdl::LightAttenuation::Linear)
{
  auto light = mdl::PointLight{};
  light.position = position;
  light.brightness = brightness;
  light.attenuation = attenuation;
  return light;
}

std::vector<float> packedBrightnesses(const DynamicLighting& lighting)
{
  auto result = std::vector<float>{};
  for (auto i = 0; i < lighting.lightCount; ++i)
  {
    result.push_back(lighting.position[size_t(i)].w());
  }
  return result;
}

} // namespace

TEST_CASE("packDynamicLighting")
{
  const auto viewPosition = vm::vec3f{0, 0, 0};

  SECTION("a map without lights packs none")
  {
    const auto lighting = packDynamicLighting(mdl::LightSources{}, viewPosition);

    CHECK(lighting.lightCount == 0);
  }

  SECTION("the lights are packed brightest first")
  {
    auto lightSources = mdl::LightSources{};
    lightSources.pointLights = {
      makeLight({100, 0, 0}, 200.0f),
      makeLight({100, 0, 0}, 600.0f),
      makeLight({100, 0, 0}, 400.0f),
    };

    const auto lighting = packDynamicLighting(lightSources, viewPosition);

    CHECK(lighting.lightCount == 3);
    CHECK(packedBrightnesses(lighting) == std::vector<float>{600.0f, 400.0f, 200.0f});
  }

  SECTION("a light which is further away contributes less")
  {
    auto lightSources = mdl::LightSources{};
    lightSources.pointLights = {
      makeLight({1000, 0, 0}, 300.0f),
      makeLight({10, 0, 0}, 300.0f),
    };

    const auto lighting = packDynamicLighting(lightSources, viewPosition);

    CHECK(lighting.position[0].xyz() == vm::vec3f{10, 0, 0});
  }

  SECTION("only the brightest lights are packed")
  {
    auto lightSources = mdl::LightSources{};
    for (size_t i = 0; i < MaxDynamicLights + 4; ++i)
    {
      lightSources.pointLights.push_back(
        makeLight({100, 0, 0}, 100.0f + float(i) * 10.0f));
    }

    const auto lighting = packDynamicLighting(lightSources, viewPosition);

    REQUIRE(lighting.lightCount == int(MaxDynamicLights));

    const auto brightnesses = packedBrightnesses(lighting);
    CHECK(brightnesses.front() == 100.0f + float(MaxDynamicLights + 3) * 10.0f);
    CHECK(brightnesses.back() == 100.0f + 4 * 10.0f);
  }

  SECTION("an inverse square light outlives a linear one of the same brightness")
  {
    // 300 units is where a linear light of 300 has faded out, while an inverse square
    // light of 300 still casts 300 * 128^2 / 300^2
    auto lightSources = mdl::LightSources{};
    lightSources.pointLights = {
      makeLight({300, 0, 0}, 300.0f, mdl::LightAttenuation::Linear),
      makeLight({300, 0, 0}, 300.0f, mdl::LightAttenuation::InverseSquare),
    };

    const auto lighting = packDynamicLighting(lightSources, viewPosition);

    REQUIRE(lighting.lightCount == 2);
    CHECK(lighting.attenuation[0].x() == float(int(mdl::LightAttenuation::InverseSquare)));
    CHECK(lighting.attenuation[1].x() == float(int(mdl::LightAttenuation::Linear)));
  }

  SECTION("a light which doesn't fade outshines a brighter one which does")
  {
    auto lightSources = mdl::LightSources{};
    lightSources.pointLights = {
      makeLight({5000, 0, 0}, 100.0f, mdl::LightAttenuation::NoFalloff),
      makeLight({5000, 0, 0}, 4000.0f, mdl::LightAttenuation::Linear),
    };

    const auto lighting = packDynamicLighting(lightSources, viewPosition);

    REQUIRE(lighting.lightCount == 2);
    CHECK(lighting.position[0].w() == 100.0f);
  }

  SECTION("an explicit falloff distance replaces the one derived from the brightness")
  {
    auto shortFalloff = makeLight({400, 0, 0}, 500.0f);
    shortFalloff.falloffDistance = 450.0f;

    auto longFalloff = makeLight({400, 0, 0}, 500.0f);
    longFalloff.falloffDistance = 10000.0f;

    auto lightSources = mdl::LightSources{};
    lightSources.pointLights = {shortFalloff, longFalloff};

    const auto lighting = packDynamicLighting(lightSources, viewPosition);

    REQUIRE(lighting.lightCount == 2);
    CHECK(lighting.attenuation[0].y() == 10000.0f);
    CHECK(lighting.attenuation[1].y() == 450.0f);
  }

  SECTION("the brightest sun is the one which is packed")
  {
    auto dim = mdl::SunLight{};
    dim.brightness = 50.0f;
    dim.color = {1, 0, 0};

    auto bright = mdl::SunLight{};
    bright.brightness = 250.0f;
    bright.color = {0, 1, 0};

    auto lightSources = mdl::LightSources{};
    lightSources.suns = {dim, bright};

    const auto lighting = packDynamicLighting(lightSources, viewPosition);

    CHECK(lighting.sun.w() == 250.0f);
    CHECK(lighting.sunColor.xyz() == vm::vec3f{0, 1, 0});
  }

  SECTION("the sky, the minimum light and the range are passed through")
  {
    auto lightSources = mdl::LightSources{};
    lightSources.sky.upperColor = {0.25f, 0.5f, 0.75f};
    lightSources.sky.upperBrightness = 30.0f;
    lightSources.sky.lowerColor = {0.75f, 0.5f, 0.25f};
    lightSources.sky.lowerBrightness = 10.0f;
    lightSources.minLight.color = {0.1f, 0.2f, 0.3f};
    lightSources.minLight.brightness = 5.0f;
    lightSources.rangeScale = 0.5f;

    const auto lighting = packDynamicLighting(lightSources, viewPosition);

    CHECK(lighting.skyUpper == vm::vec4f{0.25f, 0.5f, 0.75f, 30.0f});
    CHECK(lighting.skyLower == vm::vec4f{0.75f, 0.5f, 0.25f, 10.0f});
    CHECK(lighting.minLight == vm::vec4f{0.1f, 0.2f, 0.3f, 5.0f});
    CHECK(lighting.rangeScale == 0.5f);
  }

  SECTION("a spotlight is packed with the cosine of half its cone angle")
  {
    auto spotlight = makeLight({100, 0, 0}, 300.0f);
    spotlight.coneAngle = 60.0f;
    spotlight.direction = {1, 0, 0};

    auto lightSources = mdl::LightSources{};
    lightSources.pointLights = {spotlight};

    const auto lighting = packDynamicLighting(lightSources, viewPosition);

    REQUIRE(lighting.lightCount == 1);
    CHECK(lighting.cone[0].w() == Catch::Approx(0.86602540f));
  }

  SECTION("a light which is not a spotlight is packed with a cone nothing falls outside")
  {
    auto lightSources = mdl::LightSources{};
    lightSources.pointLights = {makeLight({100, 0, 0}, 300.0f)};

    const auto lighting = packDynamicLighting(lightSources, viewPosition);

    REQUIRE(lighting.lightCount == 1);
    CHECK(lighting.cone[0].w() > 1.0f);
  }
}

} // namespace tb::render
