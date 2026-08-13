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

#include "base/Macros.h"
#include "gl/GlUtils.h"
#include "gl/TextureBuffer.h"

#include <array>
#include <cstddef>

namespace tb::gl
{
class Gl;

/** The number of sides of a cube map. */
constexpr size_t CubeSideCount = 6;

/**
 * A cube map, which is sampled with a direction instead of with UV coordinates. Used to
 * render the sky, which surrounds the map at an infinite distance.
 */
class CubeTexture
{
private:
  size_t m_size;
  GLenum m_format;
  std::array<TextureBuffer, CubeSideCount> m_buffers;
  GLuint m_textureId = 0;

public:
  /**
   * Creates a cube map from six images with the given edge length, one per side.
   */
  CubeTexture(
    size_t size, GLenum format, std::array<TextureBuffer, CubeSideCount> buffers);
  ~CubeTexture();

  deleteCopyAndMove(CubeTexture);

  size_t size() const;
  bool isReady() const;

  void upload(Gl& gl);
  bool activate(Gl& gl) const;
  void deactivate(Gl& gl) const;
  void drop(Gl& gl);
};

} // namespace tb::gl
