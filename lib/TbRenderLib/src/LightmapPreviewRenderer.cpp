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
#include <numeric>
#include <string>
#include <tuple>
#include <vector>

namespace tb::render
{
namespace
{

/** How a surface of a compiled map is drawn, resolved once when the renderer is built. */
struct SurfaceProperties
{
  const gl::Material* material = nullptr;
  bool isSky = false;
  bool isTransparent = false;
  size_t atlasIndex = 0;

  friend bool operator==(const SurfaceProperties& lhs, const SurfaceProperties& rhs) =
    default;
};

/** A lightmap which lights everything it is applied to fully. */
gl::Texture createFullbrightAtlas()
{
  auto buffer = gl::TextureBuffer{3};
  std::memset(buffer.data(), 0xFF, buffer.size());
  return gl::Texture{
    1, 1, Color{RgbaF{}}, GL_RGB, gl::NoEmbeddedDefaults{}, std::move(buffer)};
}

gl::Texture createLightmapAtlas(const mdl::LightmapPreviewAtlas& atlas)
{
  if (
    atlas.width == 0 || atlas.height == 0
    || atlas.rgb.size() < atlas.width * atlas.height * 3)
  {
    return createFullbrightAtlas();
  }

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
 * Indicates whether the editor draws the faces which the given surface stands for
 * see-through, which is decided the way BrushRenderer decides it: the sky is drawn with
 * the opaque faces, and the rest is what the tags of the map say. A compiled map carries
 * no tags, so they are asked about the material and the entity of the surface instead.
 */
bool isTransparentSurface(
  const mdl::TagManager& tagManager,
  const mdl::LightmapPreviewSurface& surface,
  const gl::Material* material)
{
  if (mdl::isSkyMaterial(surface.materialName))
  {
    return false;
  }

  const auto& smartTags = tagManager.smartTags();
  return std::any_of(smartTags.begin(), smartTags.end(), [&](const auto& tag) {
    return std::ranges::find(tag.attributes(), mdl::TagAttributes::Transparency)
             != tag.attributes().end()
           && (tag.matchesMaterial(material)
               || (!surface.entityClassname.empty()
                   && tag.matchesClassname(surface.entityClassname)));
  });
}

std::vector<gl::Texture> createLightmapAtlases(
  const std::vector<mdl::LightmapPreviewAtlas>& atlases)
{
  auto result = std::vector<gl::Texture>{};
  result.reserve(std::max(atlases.size(), size_t(1)));

  for (const auto& atlas : atlases)
  {
    result.push_back(createLightmapAtlas(atlas));
  }

  if (result.empty())
  {
    // keep the geometry visible if the compiled map brought no lightmaps at all
    result.push_back(createFullbrightAtlas());
  }

  return result;
}

} // namespace

LightmapPreviewRenderer::LightmapPreviewRenderer(
  const mdl::LightmapPreview& preview,
  const mdl::MaterialManager& materialManager,
  const mdl::TagManager& tagManager)
  : m_lightmapAtlases{createLightmapAtlases(preview.atlases)}
{
  // resolve what every surface is drawn with before they are grouped by it
  auto properties = std::vector<SurfaceProperties>{};
  properties.reserve(preview.surfaces.size());

  for (const auto& surface : preview.surfaces)
  {
    const auto* material = materialManager.material(surface.materialName);
    properties.push_back(SurfaceProperties{
      material,
      mdl::isSkyMaterial(surface.materialName),
      isTransparentSurface(tagManager, surface, material),
      std::min(surface.atlasIndex, m_lightmapAtlases.size() - 1)});
  }

  // group the surfaces by material, and by the page of the atlas their lightmaps went
  // to, so that each of the two is bound only once
  auto surfaceOrder = std::vector<size_t>(preview.surfaces.size());
  std::iota(surfaceOrder.begin(), surfaceOrder.end(), 0);
  std::stable_sort(
    surfaceOrder.begin(), surfaceOrder.end(), [&](const auto lhs, const auto rhs) {
      return std::tie(preview.surfaces[lhs].materialName, properties[lhs].atlasIndex)
             < std::tie(preview.surfaces[rhs].materialName, properties[rhs].atlasIndex);
    });

  auto vertices = std::vector<Vertex>{};
  vertices.reserve(preview.vertices.size() * 3);

  const auto* batchSurface = static_cast<const mdl::LightmapPreviewSurface*>(nullptr);
  auto batchProperties = SurfaceProperties{};

  for (const auto surfaceIndex : surfaceOrder)
  {
    const auto& surface = preview.surfaces[surfaceIndex];
    const auto& surfaceProperties = properties[surfaceIndex];
    if (surface.vertexCount < 3)
    {
      continue;
    }

    // see RenderContext::showTransparentFaces: the editor draws these itself
    if (surfaceProperties.isTransparent)
    {
      continue;
    }

    if (
      !batchSurface || batchSurface->materialName != surface.materialName
      || batchProperties != surfaceProperties)
    {
      batchSurface = &surface;
      batchProperties = surfaceProperties;
      m_batches.push_back(Batch{
        surfaceProperties.material,
        surfaceProperties.isSky,
        surfaceProperties.atlasIndex,
        GLint(vertices.size()),
        0});
    }

    // triangulate the surface as a fan
    for (size_t i = 2; i < surface.vertexCount; ++i)
    {
      for (const auto vertexIndex : {
             surface.firstVertex,
             surface.firstVertex + i - 1,
             surface.firstVertex + i,
           })
      {
        const auto& vertex = preview.vertices[vertexIndex];
        vertices.push_back(
          Vertex{vertex.position, vertex.normal, vertex.uv, vertex.lightmapUv});
      }
    }

    m_batches.back().vertexCount =
      GLsizei(vertices.size()) - m_batches.back().firstVertex;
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

  // These faces stand in for the faces of the editor geometry, which are not drawn while
  // they are, so they are drawn at the depth the map is drawn at. Putting them in front
  // of it instead would put them in front of everything else too: the offsets which
  // separate the faces of the map from its edges converge with distance, so anything
  // wedged between them wins near the camera and loses far away from it.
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

  // these faces stand in for the faces of the editor, so they carry its grid as well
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
  }

  gl.activeTexture(GL_TEXTURE1);
  gl.enable(GL_TEXTURE_2D);

  gl.activeTexture(GL_TEXTURE0);
  gl.enable(GL_TEXTURE_2D);

  auto* activeAtlas = static_cast<gl::Texture*>(nullptr);

  for (const auto& batch : m_batches)
  {
    // The editor draws the faces with real per-pixel blending itself, sorted by distance,
    // see BrushRenderer. Whether a material blends can depend on its texture, which might
    // not have been loaded yet when the batches were built.
    if (
      !batch.isSky && batch.material
      && batch.material->effectiveBlendFunc().enable
           == gl::MaterialBlendFunc::Enable::UseFactors)
    {
      continue;
    }

    // the lightmaps of a map rarely fill more than one page, so this usually binds the
    // atlas once for all batches
    auto& lightmapAtlas = m_lightmapAtlases[batch.atlasIndex];
    if (activeAtlas != &lightmapAtlas)
    {
      gl.activeTexture(GL_TEXTURE1);
      if (activeAtlas)
      {
        activeAtlas->deactivate(gl);
      }
      lightmapAtlas.activate(gl, GL_LINEAR, GL_LINEAR);
      gl.activeTexture(GL_TEXTURE0);

      if (showLuxelGrid)
      {
        shader.set("LightmapSize", lightmapAtlas.sizef());
      }
      activeAtlas = &lightmapAtlas;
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

  gl.activeTexture(GL_TEXTURE1);
  if (activeAtlas)
  {
    activeAtlas->deactivate(gl);
  }
  // leaving the second texture unit enabled would change how anything drawn afterwards is
  // textured
  gl.disable(GL_TEXTURE_2D);
  gl.activeTexture(GL_TEXTURE0);
  gl.enable(GL_CULL_FACE);

  m_vertexArray.cleanup(gl, shader.program());
}

} // namespace tb::render
