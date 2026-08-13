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

#include "gl/CubeTexture.h"

#include "gl/GlInterface.h"

#include "kd/contracts.h"

namespace tb::gl
{

CubeTexture::CubeTexture(
  const size_t size,
  const GLenum format,
  std::array<TextureBuffer, CubeSideCount> buffers)
  : m_size{size}
  , m_format{format}
  , m_buffers{std::move(buffers)}
{
  contract_pre(m_size > 0);
}

CubeTexture::~CubeTexture() = default;

size_t CubeTexture::size() const
{
  return m_size;
}

bool CubeTexture::isReady() const
{
  return m_textureId != 0;
}

void CubeTexture::upload(Gl& gl)
{
  if (isReady())
  {
    return;
  }

  gl.genTextures(1, &m_textureId);

  gl.pixelStorei(GL_UNPACK_SWAP_BYTES, false);
  gl.pixelStorei(GL_UNPACK_LSB_FIRST, false);
  gl.pixelStorei(GL_UNPACK_ROW_LENGTH, 0);
  gl.pixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
  gl.pixelStorei(GL_UNPACK_SKIP_ROWS, 0);
  gl.pixelStorei(GL_UNPACK_ALIGNMENT, 1);

  gl.bindTexture(GL_TEXTURE_CUBE_MAP, m_textureId);

  // the sides of a cube map must not sample across their borders, or the seams show
  gl.texParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  gl.texParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gl.texParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
  gl.texParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  gl.texParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

  for (size_t i = 0; i < CubeSideCount; ++i)
  {
    gl.texImage2D(
      GLenum(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i),
      0,
      GL_RGBA,
      GLsizei(m_size),
      GLsizei(m_size),
      0,
      m_format,
      GL_UNSIGNED_BYTE,
      m_buffers[i].data());
  }

  gl.bindTexture(GL_TEXTURE_CUBE_MAP, 0);
}

bool CubeTexture::activate(Gl& gl) const
{
  if (!isReady())
  {
    return false;
  }

  gl.bindTexture(GL_TEXTURE_CUBE_MAP, m_textureId);
  return true;
}

void CubeTexture::deactivate(Gl& gl) const
{
  gl.bindTexture(GL_TEXTURE_CUBE_MAP, 0);
}

void CubeTexture::drop(Gl& gl)
{
  if (isReady())
  {
    gl.deleteTextures(1, &m_textureId);
    m_textureId = 0;
  }
}

} // namespace tb::gl
