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

#include "gl/Texture.h"
#include "gl/VertexArray.h"
#include "gl/VertexAttributeType.h"
#include "gl/VertexType.h"
#include "render/Renderable.h"

#include <string>
#include <vector>

namespace tb
{
namespace gl
{
class Material;
} // namespace gl

namespace mdl
{
struct LightmapPreview;
class MaterialManager;
class TagManager;
} // namespace mdl

namespace render
{
class RenderContext;

/**
 * Renders the lit geometry of a compiled map, previewing the result of the light compiler
 * in the editor. The materials are taken from the given material manager so that the
 * preview shows the same materials as the editor, modulated by the lightmaps that the
 * light compiler baked into the BSP file.
 */
class LightmapPreviewRenderer : public DirectRenderable
{
private:
  struct LightmapUvName
  {
    static inline const auto name = std::string{"lightmapUv"};
  };

  using Vertex = gl::VertexType<
    gl::VertexAttributeTypes::P3,
    gl::VertexAttributeTypes::N,
    gl::VertexAttributeTypes::Uv02,
    gl::GLVertexAttributeUser<LightmapUvName, GL_FLOAT, 2, false>>::Vertex;

  /**
   * A range of vertices sharing a page of the lightmap atlas and a material. The renderer
   * must be rebuilt when the materials change.
   */
  struct Batch
  {
    size_t atlasIndex;
    const gl::Material* material;
    bool isSky;
    GLint firstVertex;
    GLsizei vertexCount;
  };

  gl::VertexArray m_vertexArray;
  /** One texture per page of the lightmap atlas. */
  std::vector<gl::Texture> m_lightmapAtlases;
  std::vector<Batch> m_batches;

public:
  /**
   * The tags say which surfaces are transparent. These are left out, because the editor
   * draws the corresponding faces itself.
   */
  LightmapPreviewRenderer(
    const mdl::LightmapPreview& preview,
    const mdl::MaterialManager& materialManager,
    const mdl::TagManager& tagManager);

  void prepare(gl::Gl& gl, gl::VboManager& vboManager) override;
  void render(RenderContext& renderContext) override;

  /**
   * Releases the lightmap atlas. Must be called before the renderer is destroyed, or its
   * textures stay allocated for as long as the context lives.
   */
  void drop(gl::Gl& gl);
};

} // namespace render
} // namespace tb
