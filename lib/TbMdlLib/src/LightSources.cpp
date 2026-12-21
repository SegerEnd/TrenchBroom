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

#include "mdl/Entity.h"
#include "mdl/EntityNodeBase.h"
#include "mdl/EntityProperties.h"
#include "mdl/Map.h"
#include "mdl/MapFormat.h"
#include "mdl/WorldNode.h"

#include "kd/string_compare.h"
#include "kd/string_format.h"
#include "kd/string_utils.h"

#include "vm/scalar.h"
#include "vm/vec.h"
#include "vm/vec_io.h"

#include <cmath>
#include <optional>
#include <string>
#include <unordered_map>

namespace tb::mdl
{
namespace
{

void collectEntities(const Node& node, std::vector<const Entity*>& entities)
{
  if (const auto* entityNode = dynamic_cast<const EntityNodeBase*>(&node))
  {
    entities.push_back(&entityNode->entity());
  }
  for (const auto* child : node.children())
  {
    collectEntities(*child, entities);
  }
}

/**
 * The compilers strip the leading underscores off a key before they look up the setting
 * it names, so "_color" and "color" name the same setting to them and a map may be
 * written with either spelling.
 *
 * @see setting_container::find_setting in ericw-tools
 */
const std::string* findProperty(const Entity& entity, const std::string& key)
{
  const auto base = kdl::str_trim(key, "_");
  for (const auto& spelling : {key, base, "_" + base})
  {
    if (const auto* value = entity.property(spelling))
    {
      return value;
    }
  }
  return nullptr;
}

std::optional<float> floatProperty(const Entity& entity, const std::string& key)
{
  if (const auto* value = findProperty(entity, key))
  {
    return kdl::str_to_float(*value);
  }
  return std::nullopt;
}

std::optional<int> intProperty(const Entity& entity, const std::string& key)
{
  if (const auto* value = findProperty(entity, key))
  {
    return kdl::str_to_int(*value);
  }
  return std::nullopt;
}

std::optional<vm::vec3f> vectorProperty(const Entity& entity, const std::string& key)
{
  if (const auto* value = findProperty(entity, key))
  {
    return vm::parse<float, 3>(*value);
  }
  return std::nullopt;
}

/**
 * Colors are given either as three bytes or as three factors between 0 and 1.
 */
std::optional<vm::vec3f> colorProperty(const Entity& entity, const std::string& key)
{
  if (const auto color = vectorProperty(entity, key))
  {
    const auto maxComponent = vm::get_abs_max_component(*color);
    return maxComponent > 1.0f ? *color / 255.0f : *color;
  }
  return std::nullopt;
}

/**
 * Converts the yaw and pitch of a "mangle" property into the direction in which the light
 * travels.
 */
vm::vec3f directionFromMangle(const vm::vec3f& mangle)
{
  const auto yaw = vm::to_radians(mangle.x());
  const auto pitch = vm::to_radians(mangle.y());

  return vm::normalize(vm::vec3f{
    std::cos(yaw) * std::cos(pitch),
    std::sin(yaw) * std::cos(pitch),
    std::sin(pitch),
  });
}

std::unordered_map<std::string, vm::vec3f> collectTargetPositions(
  const std::vector<const Entity*>& entities)
{
  auto result = std::unordered_map<std::string, vm::vec3f>{};
  for (const auto* entity : entities)
  {
    if (const auto* targetname = entity->property(EntityPropertyKeys::Targetname))
    {
      result.emplace(*targetname, vm::vec3f{entity->origin()});
    }
  }
  return result;
}

/** Lights which only control shadows or which are disabled don't cast any light. */
bool castsLight(const Entity& entity)
{
  return intProperty(entity, "_nostaticlight").value_or(0) == 0
         && entity.property("_switchableshadow_target") == nullptr;
}

/**
 * How much the angle of incidence dims a surface. A light which doesn't set it, or which
 * sets it outside of its range, uses the value of worldspawn.
 */
float angleScaleOf(const Entity& entity, const float globalAngleScale)
{
  const auto angleScale =
    floatProperty(entity, "_anglescale")
      .value_or(floatProperty(entity, "_anglesense").value_or(-1.0f));
  return angleScale >= 0.0f && angleScale <= 1.0f ? angleScale : globalAngleScale;
}

LightAttenuation attenuationOf(const Entity& entity)
{
  const auto delay = intProperty(entity, "delay").value_or(0);
  return delay >= 0 && delay <= 5 ? LightAttenuation(delay) : LightAttenuation::Linear;
}

std::optional<vm::vec3f> lightDirection(
  const Entity& entity, const std::unordered_map<std::string, vm::vec3f>& targetPositions)
{
  if (const auto* target = entity.property("target"))
  {
    const auto it = targetPositions.find(*target);
    if (it != targetPositions.end())
    {
      const auto direction = it->second - vm::vec3f{entity.origin()};
      if (!vm::is_zero(direction, vm::Cf::almost_zero()))
      {
        return vm::normalize(direction);
      }
    }
  }

  if (const auto mangle = vectorProperty(entity, "mangle"))
  {
    return directionFromMangle(*mangle);
  }

  return std::nullopt;
}

/**
 * The angle of the spotlight cone in degrees. Quake 2 gives the radius of the cone in
 * "_cone", while Quake gives its diameter in "angle".
 */
float spotConeAngle(const Entity& entity)
{
  if (const auto cone = floatProperty(entity, "_cone"))
  {
    return *cone * 2.0f;
  }
  if (const auto angle = floatProperty(entity, "angle"))
  {
    return *angle;
  }

  // the default cone of Quake 2, which is the game that this preview targets
  return 20.0f;
}

void addSun(
  LightSources& lightSources,
  const Entity& entity,
  const std::unordered_map<std::string, vm::vec3f>& targetPositions,
  const float brightness,
  const float globalAngleScale)
{
  auto sun = SunLight{};
  sun.brightness = brightness;
  sun.color = colorProperty(entity, "_color")
                .value_or(colorProperty(entity, "_sunlight_color").value_or(sun.color));
  sun.angleScale = angleScaleOf(entity, globalAngleScale);
  if (const auto direction = lightDirection(entity, targetPositions))
  {
    sun.direction = *direction;
  }
  else if (const auto mangle = vectorProperty(entity, "_sunlight_mangle"))
  {
    sun.direction = directionFromMangle(*mangle);
  }

  lightSources.suns.push_back(sun);
}

void addPointLight(
  LightSources& lightSources,
  const Entity& entity,
  const std::unordered_map<std::string, vm::vec3f>& targetPositions,
  const float brightness,
  const float globalAngleScale,
  const float distanceScale)
{
  auto light = PointLight{};
  light.position = vm::vec3f{entity.origin()};
  light.brightness = brightness;
  light.color = colorProperty(entity, "_color").value_or(light.color);

  // the light compiler resets a fade scale of 0 or less to 1, and scales the distance of
  // every light by the "_dist" property of worldspawn
  const auto wait = floatProperty(entity, "wait").value_or(1.0f);
  light.wait = (wait > 0.0f ? wait : 1.0f) * distanceScale;
  light.attenuation = attenuationOf(entity);

  // the light compiler ignores a falloff distance unless the light fades linearly
  light.falloffDistance = light.attenuation == LightAttenuation::Linear
                            ? floatProperty(entity, "_falloff").value_or(0.0f)
                            : 0.0f;
  light.angleScale = angleScaleOf(entity, globalAngleScale);

  // a light which points somewhere is a spotlight
  if (const auto direction = lightDirection(entity, targetPositions))
  {
    light.direction = *direction;
    light.coneAngle = spotConeAngle(entity);

    // the inner cone can't be wider than the cone itself
    const auto softConeAngle = floatProperty(entity, "_softangle").value_or(0.0f);
    light.softConeAngle =
      softConeAngle > 0.0f && softConeAngle < light.coneAngle ? softConeAngle : 0.0f;
  }

  lightSources.pointLights.push_back(light);
}

void addSkyLight(
  AmbientLight& skyLight,
  const Entity& entity,
  const std::string& colorKey,
  const float brightness)
{
  skyLight.brightness += brightness;
  skyLight.color =
    colorProperty(entity, colorKey)
      .value_or(colorProperty(entity, "_color").value_or(vm::vec3f{1, 1, 1}));
}

void addWorldspawnLights(
  LightSources& lightSources,
  const Entity& entity,
  const MapFormat mapFormat,
  const std::unordered_map<std::string, vm::vec3f>& targetPositions)
{
  // the light compiler halves the lighting of every map which isn't for Quake 2 or later
  const auto isHalved = mapFormat == MapFormat::Standard || mapFormat == MapFormat::Valve
                        || mapFormat == MapFormat::Hexen2;
  lightSources.rangeScale =
    floatProperty(entity, "_range").value_or(isHalved ? 0.5f : 1.0f);

  if (const auto sunlight = floatProperty(entity, "_sunlight"))
  {
    auto sun = SunLight{};
    sun.brightness = *sunlight;
    sun.color = colorProperty(entity, "_sunlight_color").value_or(sun.color);
    sun.angleScale = floatProperty(entity, "_anglescale").value_or(sun.angleScale);
    if (const auto mangle = vectorProperty(entity, "_sunlight_mangle"))
    {
      sun.direction = directionFromMangle(*mangle);
    }
    else if (const auto direction = lightDirection(entity, targetPositions))
    {
      sun.direction = *direction;
    }

    lightSources.suns.push_back(sun);
  }

  if (const auto sunlight2 = floatProperty(entity, "_sunlight2"))
  {
    addSkyLight(lightSources.skyUpper, entity, "_sunlight2_color", *sunlight2);
  }
  if (const auto sunlight3 = floatProperty(entity, "_sunlight3"))
  {
    addSkyLight(lightSources.skyLower, entity, "_sunlight3_color", *sunlight3);
  }

  // the "light" property of worldspawn is another name for "_minlight"
  const auto minlight = floatProperty(entity, "_minlight")
                          .value_or(floatProperty(entity, "light").value_or(0.0f));
  if (minlight > 0.0f)
  {
    lightSources.minLight.brightness = minlight;
    lightSources.minLight.color =
      colorProperty(entity, "_minlight_color")
        .value_or(colorProperty(entity, "_mincolor").value_or(vm::vec3f{1, 1, 1}));
  }
}

} // namespace

bool isLightEntity(const Entity& entity)
{
  // The compiler asks no more of a light than that its classname begin with "light", and
  // it compares that much of it exactly, so "light_fluoro" is a light and "Light" is not.
  // Reading it any more strictly than the compiler does would leave lights out of the
  // preview which the compiled map is lit by.
  //
  // @see LoadEntities in ericw-tools
  return kdl::cs::str_is_prefix(entity.classname(), "light");
}

std::optional<vm::vec3f> lightColor(const Entity& entity)
{
  return colorProperty(entity, "_color");
}

LightSources collectLightSources(const Map& map)
{
  const auto& worldspawn = map.worldNode().entity();

  auto entities = std::vector<const Entity*>{};
  collectEntities(map.worldNode(), entities);
  const auto targetPositions = collectTargetPositions(entities);

  auto result = LightSources{};

  // lights which don't set their own angle scale or fade scale use these
  const auto globalAngleScale = angleScaleOf(worldspawn, 0.5f);
  const auto distanceScale = floatProperty(worldspawn, "_dist").value_or(1.0f);

  addWorldspawnLights(result, worldspawn, map.worldNode().mapFormat(), targetPositions);

  for (const auto* entity : entities)
  {
    if (isLightEntity(*entity) && castsLight(*entity))
    {
      const auto brightness = floatProperty(*entity, "light").value_or(300.0f);

      // a light entity can stand in for the sunlight keys of worldspawn
      if (intProperty(*entity, "_sun").value_or(0) == 1)
      {
        addSun(result, *entity, targetPositions, brightness, globalAngleScale);
      }
      else if (intProperty(*entity, "_sunlight2").value_or(0) == 1)
      {
        addSkyLight(result.skyUpper, *entity, "_color", brightness);
      }
      else if (intProperty(*entity, "_sunlight3").value_or(0) == 1)
      {
        addSkyLight(result.skyLower, *entity, "_color", brightness);
      }
      else
      {
        addPointLight(
          result, *entity, targetPositions, brightness, globalAngleScale, distanceScale);
      }
    }
  }

  return result;
}

} // namespace tb::mdl
