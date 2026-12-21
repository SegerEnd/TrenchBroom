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

#include "base/Notifier.h"
#include "base/NotifierConnection.h"
#include "mdl/Brush.h"
#include "mdl/ObjectDrop.h"
#include "ui/Tool.h"

#include "vm/vec.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace tb
{
namespace mdl
{
class BrushNode;
class Node;
} // namespace mdl

namespace render
{
class BrushRenderer;
class RenderBatch;
class RenderContext;
} // namespace render

namespace ui
{
class MapDocument;

struct ShatterParameters
{
  size_t pieceCount = 24;
  uint32_t seed = 0;
  double pushSpeed = 200.0;
};

/**
 * Shatters the selected brushes into pieces and lets the pieces fall. The user can place
 * an impact point and pick the moment of the fall at which the pieces stay in place.
 */
class ShatterTool : public Tool
{
private:
  struct Piece
  {
    mdl::Node* parent;
    mdl::Brush brush;
  };

  MapDocument& m_document;

  ShatterParameters m_parameters;
  std::optional<vm::vec3d> m_impact;

  std::vector<Piece> m_pieces;
  std::vector<mdl::DropFrame> m_frames; // empty until the pieces are dropped
  size_t m_frame = 0;

  std::vector<std::unique_ptr<mdl::BrushNode>> m_previewBrushes; // one per piece
  std::unique_ptr<render::BrushRenderer> m_brushRenderer;

  bool m_ignoreNotifications = false;

  NotifierConnection m_notifierConnection;

public:
  Notifier<> framesDidChangeNotifier;

  explicit ShatterTool(MapDocument& document);
  ~ShatterTool() override;

  const ShatterParameters& parameters() const;
  void setParameters(const ShatterParameters& parameters);

  const std::optional<vm::vec3d>& impact() const;
  void setImpact(const std::optional<vm::vec3d>& impact);

  /** Computes the entire fall and shows its first frame. */
  void drop();
  size_t frameCount() const;
  void setFrame(size_t frame);

  /** Undoes the fall or else removes the impact. */
  bool cancel();
  void commit();

  void render(render::RenderContext& renderContext, render::RenderBatch& renderBatch);

private:
  bool doActivate() override;
  bool doDeactivate() override;

  void reset();
  void clearPieces();
  void updatePieces();
  void updatePreview();
  void setFrames(std::vector<mdl::DropFrame> frames);
};

} // namespace ui
} // namespace tb
