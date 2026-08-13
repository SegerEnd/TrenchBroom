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

#pragma once

#include "vm/vec.h"

#include <optional>
#include <vector>

namespace tb::mdl
{
class Entity;
class Map;
class Node;

/**
 * The attenuation formula of a light, chosen with its "delay" property.
 */
enum class LightAttenuation
{
  Linear = 0,
  Inverse = 1,
  InverseSquare = 2,
  NoFalloff = 3,
  LocalMinLight = 4,
  InverseSquareA = 5,
};

/**
 * A light entity of a map. A light with a cone angle greater than 0 is a spotlight.
 */
struct PointLight
{
  vm::vec3f position;
  vm::vec3f color = {1, 1, 1};
  float brightness = 300.0f;
  float wait = 1.0f;
  LightAttenuation attenuation = LightAttenuation::Linear;
  /** The distance at which the light drops to 0, or 0 if it is derived from wait. */
  float falloffDistance = 0.0f;
  float angleScale = 0.5f;

  vm::vec3f direction = {0, 0, -1};
  /** The angle of the spotlight cone in degrees, or 0 if this is not a spotlight. */
  float coneAngle = 0.0f;
  /** The angle of the inner spotlight cone in degrees, or 0 if there is none. */
  float softConeAngle = 0.0f;
};

/**
 * A sun, i.e. a light which shines from an infinite distance in a fixed direction.
 */
struct SunLight
{
  /** The direction in which the light travels. */
  vm::vec3f direction = {0, 0, -1};
  vm::vec3f color = {1, 1, 1};
  float brightness = 0.0f;
  float angleScale = 0.5f;
};

/**
 * The light which the sky emits, from the "_sunlight2" and "_sunlight3" properties. The
 * light compiler emits it from a dome of suns, which is approximated here by lighting the
 * upper and the lower hemisphere separately.
 */
struct SkyLight
{
  vm::vec3f upperColor = {1, 1, 1};
  float upperBrightness = 0.0f;
  vm::vec3f lowerColor = {1, 1, 1};
  float lowerBrightness = 0.0f;
};

/**
 * The least amount of light which every surface receives. Unlike the other lights, it is
 * not added to them, but raises each color channel to at least its own value.
 */
struct MinLight
{
  vm::vec3f color = {1, 1, 1};
  float brightness = 0.0f;
};

/**
 * The lights of a map, in the form in which the light compiler reads them.
 */
struct LightSources
{
  std::vector<PointLight> pointLights;
  std::vector<SunLight> suns;
  SkyLight sky;
  MinLight minLight;
  /** Scales the lighting of the whole map, from the "_range" property. */
  float rangeScale = 1.0f;
};

/**
 * Collects the lights of the given map, reading the same entity properties as the light
 * compiler. Lights which don't cast light, such as switchable shadow templates, are
 * skipped.
 */
LightSources collectLightSources(const Map& map);

/**
 * Whether the light compiler will read the entity as one of the lights of the map, which
 * it does by the classname alone.
 */
bool isLightEntity(const Entity& entity);

/**
 * The color of the light the entity casts, with its components between 0 and 1, or nullopt
 * if it doesn't give one and the compiler will light the map with plain white.
 */
std::optional<vm::vec3f> lightColor(const Entity& entity);

} // namespace tb::mdl
