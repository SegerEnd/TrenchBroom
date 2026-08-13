/*
 Copyright (C) 2010 Kristian Duske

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

#include "render/FaceRenderer.h"

#include "base/PreferenceManager.h"
#include "gl/ActiveShader.h"
#include "gl/Camera.h"
#include "gl/CubeTexture.h"
#include "gl/GlInterface.h"
#include "gl/GlUtils.h"
#include "gl/Material.h"
#include "gl/MaterialRenderFunc.h"
#include "gl/PrimType.h"
#include "gl/Shaders.h"
#include "gl/Texture.h"
#include "mdl/SkyBox.h"
#include "prefs/Preferences.h"
#include "render/BrushRendererArrays.h"
#include "render/DynamicLighting.h"
#include "render/RenderBatch.h"
#include "render/RenderContext.h"

namespace tb::render
{

namespace
{

class RenderFunc : public gl::MaterialRenderFunc
{
private:
  gl::ActiveShader& m_shader;
  bool m_applyMaterial;
  Color m_defaultColor;
  int m_minFilter;
  int m_magFilter;

public:
  RenderFunc(
    gl::ActiveShader& shader,
    const bool applyMaterial,
    Color defaultColor,
    const int minFilter,
    const int magFilter)
    : m_shader{shader}
    , m_applyMaterial{applyMaterial}
    , m_defaultColor{std::move(defaultColor)}
    , m_minFilter{minFilter}
    , m_magFilter{magFilter}
  {
  }

  void before(gl::Gl& gl, const gl::Material* material) override
  {
    if (const auto* texture = gl::getTexture(material))
    {
      material->activate(gl, m_minFilter, m_magFilter);
      m_shader.set("ApplyMaterial", m_applyMaterial);
      m_shader.set("Color", texture->averageColor());
      // The luxel grid multiplies the UV coordinates back out to texel coordinates, so
      // this has to be the size the face divided them by, clamp and all.
      m_shader.set("MaterialSize", vm::max(texture->sizef(), vm::vec2f{1, 1}));
    }
    else
    {
      m_shader.set("ApplyMaterial", false);
      m_shader.set("Color", m_defaultColor);
      // without a material there are no texel coordinates to draw the luxel grid across
      m_shader.set("MaterialSize", vm::vec2f{0, 0});
    }
  }

  void after(gl::Gl& gl, const gl::Material* material) override
  {
    if (material)
    {
      material->deactivate(gl);
    }
  }
};

} // namespace

FaceRenderer::FaceRenderer() = default;

FaceRenderer::FaceRenderer(
  std::shared_ptr<BrushVertexArray> vertexArray,
  std::shared_ptr<MaterialToBrushIndicesMap> indexArrayMap,
  Color faceColor)
  : m_vertexArray{std::move(vertexArray)}
  , m_indexArrayMap{std::move(indexArrayMap)}
  , m_faceColor{std::move(faceColor)}
{
}

void FaceRenderer::setGrayscale(const bool grayscale)
{
  m_grayscale = grayscale;
}

void FaceRenderer::setTint(const bool tint)
{
  m_tint = tint;
}

void FaceRenderer::setTintColor(const Color& color)
{
  m_tintColor = color;
}

void FaceRenderer::setAlpha(const float alpha)
{
  m_alpha = alpha;
}

void FaceRenderer::setLuxelGrid(const mdl::LuxelGrid& luxelGrid)
{
  m_luxelGrid = luxelGrid;
}

void FaceRenderer::render(RenderBatch& renderBatch)
{
  renderBatch.add(this);
}

void FaceRenderer::prepare(gl::Gl& gl, gl::VboManager& vboManager)
{
  m_vertexArray->prepare(gl, vboManager);

  for (const auto& [material, brushIndexHolderPtr] : *m_indexArrayMap)
  {
    brushIndexHolderPtr->prepare(gl, vboManager);
  }
}

void FaceRenderer::render(RenderContext& context)
{
  auto& gl = context.gl();

  auto& shaderManager = context.shaderManager();
  auto shader = gl::ActiveShader{gl, shaderManager, gl::Shaders::FaceShader};

  if (!m_indexArrayMap->empty() && m_vertexArray->setup(gl, shader.program()))
  {
    auto& prefs = PreferenceManager::instance();

    const auto applyMaterial = context.showMaterials();
    const auto shadeFaces = context.shadeFaces();
    const auto showFog = context.showFog();

    gl.enable(GL_TEXTURE_2D);
    gl.activeTexture(GL_TEXTURE0);
    shader.set("Brightness", prefs.get(Preferences::Brightness));
    shader.set("RenderGrid", context.showGrid());
    shader.set("GridSize", static_cast<float>(context.gridSize()));
    shader.set("GridAlpha", prefs.get(Preferences::GridAlpha));
    shader.set("ApplyMaterial", applyMaterial);
    shader.set("Material", 0);
    shader.set("ApplyTinting", m_tint);
    if (m_tint)
    {
      shader.set("TintColor", m_tintColor);
    }
    shader.set("GrayScale", m_grayscale);
    shader.set("CameraPosition", context.camera().position());
    shader.set("ShadeFaces", shadeFaces);
    shader.set("ShowFog", showFog);
    shader.set("Alpha", m_alpha);
    shader.set("EnableMasked", false);

    // the context decides whether to show the grid, this renderer which one
    const auto showLuxelGrid = context.luxelGrid().has_value();
    shader.set("ShowLuxelGrid", showLuxelGrid);
    if (showLuxelGrid)
    {
      shader.set("LuxelSize", m_luxelGrid.size);
      shader.set("LuxelWorldSpace", m_luxelGrid.worldSpace);
      shader.set("LuxelGridColor", prefs.get(Preferences::LuxelGridColor).to<RgbF>());
    }

    // shade the faces with the lights of the map, if the lighting preview is enabled
    if (const auto* dynamicLighting = context.dynamicLighting())
    {
      shader.set("ApplyLighting", true);
      shader.set("LightingExposure", prefs.get(Preferences::LightmapPreviewExposure));
      shader.set("LightmapOnly", prefs.get(Preferences::LightmapOnly));
      setDynamicLightingUniforms(shader, *dynamicLighting);
    }
    else
    {
      shader.set("ApplyLighting", false);
    }

    // sky faces show the sky of the map instead of their material
    const auto* skyTexture = context.skyTexture();
    shader.set("Sky", 2);
    shader.set("ApplySky", false);
    if (skyTexture)
    {
      gl.activeTexture(GL_TEXTURE0 + 2);
      skyTexture->activate(gl);
      gl.activeTexture(GL_TEXTURE0);
    }

    shader.set("ShowSoftMapBounds", !context.softMapBounds().is_empty());
    shader.set("SoftMapBoundsMin", context.softMapBounds().min);
    shader.set("SoftMapBoundsMax", context.softMapBounds().max);
    shader.set(
      "SoftMapBoundsColor",
      RgbaF{prefs.get(Preferences::SoftMapBoundsColor).to<RgbF>(), 0.1f});

    auto func = RenderFunc{
      shader,
      applyMaterial,
      m_faceColor,
      context.minFilterMode(),
      context.magFilterMode()};

    if (m_alpha < 1.0f)
    {
      gl.depthMask(GL_FALSE);
    }

    // The lit faces of a compiled map are drawn over the editor geometry, which would
    // cover the tint that marks a face as selected. Rather than draw the face again on
    // top, which would replace its baked lighting with an unlit copy that doesn't quite
    // line up with it, the tint is multiplied into what is already on screen.
    const auto tintOverlay = m_tint && context.showLightingPreview();
    shader.set("TintOnly", tintOverlay);
    if (tintOverlay)
    {
      gl::glSetEdgeOffset(gl, 2.0);
      gl.depthMask(GL_FALSE);
      gl.blendFunc(GL_DST_COLOR, GL_ZERO);
    }

    for (const auto& [material, brushIndexHolderPtr] : *m_indexArrayMap)
    {
      if (brushIndexHolderPtr->hasValidIndices())
      {
        const auto* texture = getTexture(material);
        const auto enableMasked = texture && texture->mask() == gl::TextureMask::On;

        // set any per-material uniforms
        shader.set("EnableMasked", enableMasked);
        // a face can have no material at all, which is never the sky
        shader.set(
          "ApplySky",
          skyTexture != nullptr && material != nullptr
            && mdl::isSkyMaterial(material->name()));

        func.before(gl, material);
        brushIndexHolderPtr->setup(gl);
        brushIndexHolderPtr->render(gl, gl::PrimType::Triangles);
        brushIndexHolderPtr->cleanup(gl);
        func.after(gl, material);
      }
    }
    if (m_alpha < 1.0f)
    {
      gl.depthMask(GL_TRUE);
    }

    if (tintOverlay)
    {
      shader.set("TintOnly", false);
      gl.blendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
      gl.depthMask(GL_TRUE);
      gl::glResetEdgeOffset(gl);
    }

    if (skyTexture)
    {
      gl.activeTexture(GL_TEXTURE0 + 2);
      skyTexture->deactivate(gl);
      gl.activeTexture(GL_TEXTURE0);
    }

    m_vertexArray->cleanup(gl, shader.program());
  }
}

} // namespace tb::render
