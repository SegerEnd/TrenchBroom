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


#include "ui/ShatterToolController.h"

#include "mdl/BrushNode.h"
#include "mdl/Hit.h"
#include "mdl/HitFilter.h"
#include "mdl/PickResult.h"
#include "render/RenderContext.h"
#include "ui/InputState.h"
#include "ui/ShatterTool.h"

namespace tb::ui
{

ShatterToolController::ShatterToolController(ShatterTool& tool)
  : m_tool{tool}
{
}

Tool& ShatterToolController::tool()
{
  return m_tool;
}

const Tool& ShatterToolController::tool() const
{
  return m_tool;
}

bool ShatterToolController::mouseClick(const InputState& inputState)
{
  using namespace mdl::HitFilters;

  if (
    !inputState.mouseButtonsPressed(MouseButtons::Left)
    || !inputState.modifierKeysPressed(ModifierKeys::None))
  {
    return false;
  }

  const auto& hit =
    inputState.pickResult().first(type(mdl::BrushNode::BrushHitType) && selected());
  if (!hit.isMatch())
  {
    return false;
  }

  m_tool.setImpact(hit.hitPoint());
  return true;
}

void ShatterToolController::setRenderOptions(
  const InputState&, render::RenderContext& renderContext) const
{
  renderContext.setHideSelection();
  renderContext.setForceHideSelectionGuide();
}

void ShatterToolController::render(
  const InputState&,
  render::RenderContext& renderContext,
  render::RenderBatch& renderBatch)
{
  m_tool.render(renderContext, renderBatch);
}

bool ShatterToolController::cancel()
{
  return m_tool.cancel();
}

} // namespace tb::ui
