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

#include "render/DynamicLighting.h"

#include "gl/ActiveShader.h"
#include "mdl/LightSources.h"

#include "vm/scalar.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace tb::render
{
namespace
{

/** The light compiler scales the distance of a light by this factor. */
constexpr auto LightFalloffScale = 128.0f;

/** A light which is not a spotlight has a cone which no direction can fall outside of. */
constexpr auto NoCone = 2.0f;

/**
 * Returns the amount of light which the given light emits towards a surface at the given
 * distance, using the same formulas as the light compiler.
 */
float lightValueAtDistance(const mdl::PointLight& light, const float distance)
{
  const auto scaledDistance = distance * light.wait;

  switch (light.attenuation)
  {
  case mdl::LightAttenuation::NoFalloff:
  case mdl::LightAttenuation::LocalMinLight:
    return light.brightness;
  case mdl::LightAttenuation::Inverse:
    return light.brightness * LightFalloffScale / std::max(scaledDistance, 1.0f);
  case mdl::LightAttenuation::InverseSquare:
  case mdl::LightAttenuation::InverseSquareA: {
    const auto value = light.attenuation == mdl::LightAttenuation::InverseSquareA
                         ? scaledDistance + LightFalloffScale
                         : scaledDistance;
    return light.brightness * LightFalloffScale * LightFalloffScale
           / std::max(value * value, 1.0f);
  }
  case mdl::LightAttenuation::Linear:
    break;
  }

  // a light with an explicit falloff distance fades out over that distance
  return light.falloffDistance > 0.0f
           ? light.brightness * std::max(1.0f - distance / light.falloffDistance, 0.0f)
           : std::max(light.brightness - scaledDistance, 0.0f);
}

float coneCosine(const float angle)
{
  return angle > 0.0f ? std::cos(vm::to_radians(angle) / 2.0f) : NoCone;
}

} // namespace

DynamicLighting packDynamicLighting(
  const mdl::LightSources& lightSources, const vm::vec3f& viewPosition)
{
  // only a limited number of lights fit into the shader, so keep the ones which
  // contribute the most light where the camera is, in one pass and without copying them
  auto brightest =
    std::array<std::pair<float, const mdl::PointLight*>, MaxDynamicLights>{};
  auto lightCount = size_t(0);

  for (const auto& light : lightSources.pointLights)
  {
    const auto value =
      lightValueAtDistance(light, vm::length(light.position - viewPosition));

    if (lightCount == MaxDynamicLights)
    {
      if (value <= brightest[lightCount - 1].first)
      {
        continue;
      }
      brightest[lightCount - 1] = {value, &light};
    }
    else
    {
      brightest[lightCount++] = {value, &light};
    }

    for (auto i = lightCount - 1; i > 0 && brightest[i].first > brightest[i - 1].first;
         --i)
    {
      std::swap(brightest[i], brightest[i - 1]);
    }
  }

  auto result = DynamicLighting{};
  result.lightCount = int(lightCount);

  for (size_t i = 0; i < lightCount; ++i)
  {
    const auto& light = *brightest[i].second;

    result.position[i] = vm::vec4f{light.position, light.brightness};
    result.color[i] = vm::vec4f{light.color, light.wait};
    result.cone[i] = vm::vec4f{light.direction, coneCosine(light.coneAngle)};
    result.attenuation[i] = vm::vec4f{
      float(light.attenuation),
      light.falloffDistance,
      light.angleScale,
      coneCosine(light.softConeAngle),
    };
  }

  // the shader shades with a single sun, so use the brightest one
  if (const auto sun = std::ranges::max_element(
        lightSources.suns,
        [](const auto& lhs, const auto& rhs) { return lhs.brightness < rhs.brightness; });
      sun != lightSources.suns.end())
  {
    result.sun = vm::vec4f{sun->direction, sun->brightness};
    result.sunColor = vm::vec4f{sun->color, sun->angleScale};
  }

  result.skyUpper =
    vm::vec4f{lightSources.sky.upperColor, lightSources.sky.upperBrightness};
  result.skyLower =
    vm::vec4f{lightSources.sky.lowerColor, lightSources.sky.lowerBrightness};
  result.minLight =
    vm::vec4f{lightSources.minLight.color, lightSources.minLight.brightness};
  result.rangeScale = lightSources.rangeScale;

  return result;
}

void setDynamicLightingUniforms(gl::ActiveShader& shader, const DynamicLighting& lighting)
{
  shader.set("LightCount", lighting.lightCount);

  // every element is uploaded, even the unused ones, because the shader indexes the
  // arrays dynamically
  shader.set("LightPosition", lighting.position.data(), MaxDynamicLights);
  shader.set("LightColor", lighting.color.data(), MaxDynamicLights);
  shader.set("LightCone", lighting.cone.data(), MaxDynamicLights);
  shader.set("LightAttenuation", lighting.attenuation.data(), MaxDynamicLights);

  shader.set("SunDirection", lighting.sun);
  shader.set("SunColor", lighting.sunColor);
  shader.set("SkyUpperLight", lighting.skyUpper);
  shader.set("SkyLowerLight", lighting.skyLower);
  shader.set("MinLight", lighting.minLight);
  shader.set("RangeScale", lighting.rangeScale);
}

} // namespace tb::render
