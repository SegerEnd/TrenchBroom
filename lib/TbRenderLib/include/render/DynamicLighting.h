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

#include <array>
#include <cstddef>

namespace tb
{
namespace gl
{
class ActiveShader;
} // namespace gl

namespace mdl
{
struct LightSources;
} // namespace mdl

namespace render
{

/**
 * The number of lights which can shade a face at once. Must be kept in sync with
 * MaxLights in Lighting.fragsh.
 */
constexpr size_t MaxDynamicLights = 12;

/**
 * The lights which shade the faces of the map, packed for the shader.
 */
struct DynamicLighting
{
  int lightCount = 0;
  /** xyz: position, w: brightness */
  std::array<vm::vec4f, MaxDynamicLights> position = {};
  /** rgb: color, w: fade scale */
  std::array<vm::vec4f, MaxDynamicLights> color = {};
  /** xyz: direction, w: cosine of the cone angle, or 2 if the light is not a spotlight */
  std::array<vm::vec4f, MaxDynamicLights> cone = {};
  /** x: attenuation formula, y: falloff distance, z: angle scale, w: cosine of the inner
   * cone angle */
  std::array<vm::vec4f, MaxDynamicLights> attenuation = {};

  /** xyz: direction, w: brightness */
  vm::vec4f sun = {};
  /** rgb: color, w: angle scale */
  vm::vec4f sunColor = {};
  /** rgb: color, w: brightness of the light from the upper sky dome */
  vm::vec4f skyUpper = {};
  /** rgb: color, w: brightness of the light from the lower sky dome */
  vm::vec4f skyLower = {};
  /** rgb: color, w: brightness of the least light every surface receives */
  vm::vec4f minLight = {};
  /** scales the lighting of the whole map */
  float rangeScale = 1.0f;
};

/**
 * Packs the given lights for the shader. Since only a limited number of lights can shade
 * a face at once, the lights which contribute the most light at the given position are
 * chosen.
 */
DynamicLighting packDynamicLighting(
  const mdl::LightSources& lightSources, const vm::vec3f& viewPosition);

/**
 * Passes the given lights to the currently active shader.
 */
void setDynamicLightingUniforms(
  gl::ActiveShader& shader, const DynamicLighting& lighting);

} // namespace render
} // namespace tb
