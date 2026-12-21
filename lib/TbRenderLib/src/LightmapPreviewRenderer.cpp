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

#include "render/LightmapPreviewRenderer.h"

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
#include "mdl/LightmapPreview.h"
#include "mdl/MaterialManager.h"
#include "mdl/SkyBox.h"
#include "mdl/Tag.h"
#include "mdl/TagAttribute.h"
#include "mdl/TagManager.h"
#include "prefs/Preferences.h"
#include "render/RenderContext.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <tuple>
#include <vector>

namespace tb::render
{
namespace
{

gl::Texture createLightmapAtlas(const mdl::LightmapPreviewAtlas& atlas)
{
  auto buffer = gl::TextureBuffer{atlas.rgb.size()};
  std::memcpy(buffer.data(), atlas.rgb.data(), atlas.rgb.size());

  return gl::Texture{
    atlas.width,
    atlas.height,
    Color{RgbaF{}},
    GL_RGB,
    gl::NoEmbeddedDefaults{},
    std::move(buffer)};
}

/**
 * Decides which faces are transparent in the same way as BrushRenderer. A compiled map
 * has nothing to tag, so the tags are matched against the material and the entity
 * instead.
 */
bool isTransparentSurface(
  const mdl::TagManager& tagManager,
  const mdl::LightmapPreviewSurface& surface,
  const gl::Material* material)
{
  return std::ranges::any_of(tagManager.smartTags(), [&](const auto& tag) {
    return std::ranges::find(tag.attributes(), mdl::TagAttributes::Transparency)
             != tag.attributes().end()
           && (tag.matchesMaterial(material)
               || (!surface.entityClassname.empty()
                   && tag.matchesClassname(surface.entityClassname)));
  });
}

} // namespace

LightmapPreviewRenderer::LightmapPreviewRenderer(
  const mdl::LightmapPreview& preview,
  const mdl::MaterialManager& materialManager,
  const mdl::TagManager& tagManager)
{
  for (const auto& atlas : preview.atlases)
  {
    m_lightmapAtlases.push_back(createLightmapAtlas(atlas));
  }

  auto batches =
    std::map<std::tuple<size_t, const gl::Material*, bool>, std::vector<Vertex>>{};

  for (const auto& surface : preview.surfaces)
  {
    const auto* material = materialManager.material(surface.materialName);
    const auto isSky = mdl::isSkyMaterial(surface.materialName);
    if (!isSky && isTransparentSurface(tagManager, surface, material))
    {
      continue;
    }

    // triangulate the surface as a fan
    auto& vertices = batches[{surface.atlasIndex, material, isSky}];
    for (size_t i = 2; i < surface.vertexCount; ++i)
    {
      for (const auto offset : {size_t(0), i - 1, i})
      {
        const auto& vertex = preview.vertices[surface.firstVertex + offset];
        vertices.emplace_back(
          vertex.position, vertex.normal, vertex.uv, vertex.lightmapUv);
      }
    }
  }

  auto vertices = std::vector<Vertex>{};
  for (const auto& [key, batchVertices] : batches)
  {
    const auto& [atlasIndex, material, isSky] = key;
    m_batches.push_back(Batch{
      atlasIndex,
      material,
      isSky,
      GLint(vertices.size()),
      GLsizei(batchVertices.size())});
    vertices.insert(vertices.end(), batchVertices.begin(), batchVertices.end());
  }
  m_vertexArray = gl::VertexArray::move(std::move(vertices));
}

void LightmapPreviewRenderer::prepare(gl::Gl& gl, gl::VboManager& vboManager)
{
  m_vertexArray.prepare(gl, vboManager);

  for (auto& lightmapAtlas : m_lightmapAtlases)
  {
    if (!lightmapAtlas.isReady())
    {
      lightmapAtlas.upload(gl);
    }
  }
}

void LightmapPreviewRenderer::drop(gl::Gl& gl)
{
  for (auto& lightmapAtlas : m_lightmapAtlases)
  {
    lightmapAtlas.drop(gl);
  }
}

void LightmapPreviewRenderer::render(RenderContext& renderContext)
{
  auto& gl = renderContext.gl();

  auto shader =
    gl::ActiveShader{gl, renderContext.shaderManager(), gl::Shaders::LightmapFaceShader};

  if (!m_vertexArray.setup(gl, shader.program()))
  {
    return;
  }

  // the faces of a compiled map are wound for the engine, so don't cull them here
  gl.disable(GL_CULL_FACE);

  // these faces replace the opaque faces of the editor, so they are drawn at their depth
  gl.enable(GL_DEPTH_TEST);
  gl.depthFunc(GL_LEQUAL);
  gl::glResetEdgeOffset(gl);

  shader.set("Material", 0);
  shader.set("Lightmap", 1);
  shader.set("Sky", 2);
  shader.set("ApplySky", false);
  shader.set("LightmapOnly", pref(Preferences::LightmapOnly));
  shader.set("LightingExposure", pref(Preferences::LightmapPreviewExposure));
  shader.set("CameraPosition", renderContext.camera().position());

  shader.set("RenderGrid", renderContext.showGrid());
  shader.set("GridSize", static_cast<float>(renderContext.gridSize()));
  shader.set("GridAlpha", pref(Preferences::GridAlpha));

  // the shader works the luxel grid out from the lightmap coordinates themselves
  const auto showLuxelGrid = renderContext.luxelGrid().has_value();
  shader.set("ShowLuxelGrid", showLuxelGrid);
  if (showLuxelGrid)
  {
    shader.set("LuxelGridColor", pref(Preferences::LuxelGridColor).to<RgbF>());
  }

  const auto* skyTexture = renderContext.skyTexture();
  if (skyTexture)
  {
    gl.activeTexture(GL_TEXTURE0 + 2);
    skyTexture->activate(gl);
    gl.activeTexture(GL_TEXTURE0);
  }

  gl.enable(GL_TEXTURE_2D);

  const auto* activeAtlas = static_cast<const gl::Texture*>(nullptr);

  for (const auto& batch : m_batches)
  {
    // The editor draws blended faces itself, too. This depends on the texture, which
    // might not have been loaded yet when the batches were built.
    if (
      !batch.isSky && batch.material
      && batch.material->effectiveBlendFunc().enable
           == gl::MaterialBlendFunc::Enable::UseFactors)
    {
      continue;
    }

    const auto& lightmapAtlas = m_lightmapAtlases[batch.atlasIndex];
    if (activeAtlas != &lightmapAtlas)
    {
      activeAtlas = &lightmapAtlas;
      gl.activeTexture(GL_TEXTURE0 + 1);
      lightmapAtlas.activate(gl, GL_LINEAR, GL_LINEAR);
      gl.activeTexture(GL_TEXTURE0);
      shader.set("LightmapSize", lightmapAtlas.sizef());
    }

    const auto* texture = gl::getTexture(batch.material);
    const auto applyMaterial = texture != nullptr && renderContext.showMaterials();

    const auto color = texture ? texture->averageColor() : Color{RgbaF{1, 1, 1, 1}};
    const auto materialSize = texture ? texture->sizef() : vm::vec2f{1, 1};

    shader.set("ApplyMaterial", applyMaterial);
    shader.set("Color", color);
    shader.set("MaterialSize", materialSize);
    gl::setAlphaFuncUniforms(shader, batch.material);
    shader.set("ApplySky", skyTexture != nullptr && batch.isSky);

    if (applyMaterial)
    {
      batch.material->activate(
        gl, renderContext.minFilterMode(), renderContext.magFilterMode());
    }

    m_vertexArray.render(
      gl, gl::PrimType::Triangles, batch.firstVertex, batch.vertexCount);

    if (applyMaterial)
    {
      batch.material->deactivate(gl);
    }
  }

  if (skyTexture)
  {
    gl.activeTexture(GL_TEXTURE0 + 2);
    skyTexture->deactivate(gl);
  }

  if (activeAtlas)
  {
    gl.activeTexture(GL_TEXTURE0 + 1);
    activeAtlas->deactivate(gl);
  }
  gl.activeTexture(GL_TEXTURE0);
  gl.enable(GL_CULL_FACE);

  m_vertexArray.cleanup(gl, shader.program());
}

} // namespace tb::render
