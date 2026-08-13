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

#pragma once

#include "base/Macros.h"
#include "gl/GlUtils.h"
#include "mdl/LuxelGrid.h"
#include "render/Transformation.h"

#include "vm/bbox.h"

#include <optional>

namespace tb
{
namespace gl
{
class Camera;
class CubeTexture;
class FontManager;
class Gl;
class ShaderManager;
} // namespace gl

namespace render
{
struct DynamicLighting;

enum class RenderMode
{
  Render3D,
  Render2D
};

class RenderContext
{
private:
  enum class ShowSelectionGuide
  {
    Show,
    Hide,
    ForceShow,
    ForceHide
  };

  // general context for any rendering view
  gl::Gl& m_gl;
  RenderMode m_renderMode;
  const gl::Camera& m_camera;
  Transformation m_transformation;
  gl::FontManager& m_fontManager;
  gl::ShaderManager& m_shaderManager;

  int m_textureMinFilter = GL_NEAREST_MIPMAP_NEAREST;
  int m_textureMagFilter = GL_NEAREST;

  // settings for any map rendering view
  bool m_showMaterials = true;
  bool m_showFaces = true;
  bool m_showEdges = true;
  bool m_shadeFaces = true;

  bool m_showPointEntities = true;
  bool m_showPointEntityModels = true;
  bool m_showEntityClassnames = true;

  bool m_showGroupBounds = true;
  bool m_showBrushEntityBounds = true;
  bool m_showPointEntityBounds = true;

  bool m_showFog = false;

  /** The lights to shade the faces with, or null to render them unlit. */
  const DynamicLighting* m_dynamicLighting = nullptr;

  /** The sky to show on sky faces, or null to show their material instead. */
  const gl::CubeTexture* m_skyTexture = nullptr;

  /** Whether the lit faces of a compiled map are drawn over the editor geometry. */
  bool m_showLightingPreview = false;

  /** The grid the light compiler will sample the faces on, or nullopt to not show it. */
  std::optional<mdl::LuxelGrid> m_luxelGrid;

  bool m_showGrid = true;
  double m_gridSize = 4;
  float m_dpiScale = 1.0;

  bool m_hideSelection = false;
  bool m_tintSelection = false;

  ShowSelectionGuide m_showSelectionGuide = ShowSelectionGuide::Hide;
  vm::bbox3f m_softMapBounds;

public:
  RenderContext(
    gl::Gl& gl,
    RenderMode renderMode,
    const gl::Camera& camera,
    gl::FontManager& fontManager,
    gl::ShaderManager& shaderManager);

  deleteCopyAndMove(RenderContext);

  gl::Gl& gl();

  bool render2D() const;
  bool render3D() const;

  const gl::Camera& camera() const;
  Transformation& transformation();
  gl::FontManager& fontManager();
  gl::ShaderManager& shaderManager();

  int minFilterMode() const;
  int magFilterMode() const;
  void setFilterMode(int minFilter, int magFilter);

  bool showMaterials() const;
  void setShowMaterials(bool showMaterials);

  bool showFaces() const;
  void setShowFaces(bool showFaces);

  /**
   * Whether the opaque faces of the editor geometry are drawn. The lighting preview draws
   * the faces of the compiled map in their place.
   */
  bool showOpaqueFaces() const;

  /**
   * Whether the see-through faces of the editor geometry are drawn. The compilers throw
   * away the brushes behind some of them, such as clip and skip brushes, so the compiled
   * map holds no faces which could stand in for these.
   */
  bool showTransparentFaces() const;

  bool showEdges() const;
  void setShowEdges(bool showEdges);

  bool shadeFaces() const;
  void setShadeFaces(bool shadeFaces);

  bool showPointEntities() const;
  void setShowPointEntities(bool showPointEntities);

  bool showPointEntityModels() const;
  void setShowPointEntityModels(bool showPointEntityModels);

  bool showEntityClassnames() const;
  void setShowEntityClassnames(bool showEntityClassnames);

  bool showGroupBounds() const;
  void setShowGroupBounds(bool showGroupBounds);

  bool showBrushEntityBounds() const;
  void setShowBrushEntityBounds(bool showBrushEntityBounds);

  bool showPointEntityBounds() const;
  void setShowPointEntityBounds(bool showPointEntityBounds);

  bool showFog() const;
  void setShowFog(bool showFog);

  const DynamicLighting* dynamicLighting() const;
  void setDynamicLighting(const DynamicLighting* dynamicLighting);

  const gl::CubeTexture* skyTexture() const;
  void setSkyTexture(const gl::CubeTexture* skyTexture);

  bool showLightingPreview() const;
  void setShowLightingPreview(bool showLightingPreview);

  const std::optional<mdl::LuxelGrid>& luxelGrid() const;
  void setLuxelGrid(const std::optional<mdl::LuxelGrid>& luxelGrid);

  bool showGrid() const;
  void setShowGrid(bool showGrid);

  const vm::bbox3f& softMapBounds() const;
  void setSoftMapBounds(const vm::bbox3f& softMapBounds);

  double gridSize() const;
  void setGridSize(double gridSize);

  float dpiScale() const;
  void setDpiScale(float dpiScale);

  bool hideSelection() const;
  void setHideSelection();

  bool tintSelection() const;
  void clearTintSelection();

  bool showSelectionGuide() const;
  void setShowSelectionGuide();
  void setHideSelectionGuide();
  void setForceShowSelectionGuide();
  void setForceHideSelectionGuide();

private:
  void setShowSelectionGuide(ShowSelectionGuide showSelectionGuide);
};

} // namespace render
} // namespace tb
