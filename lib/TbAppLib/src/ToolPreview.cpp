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


#include "ui/ToolPreview.h"

#include "base/PreferenceManager.h"
#include "prefs/Preferences.h"
#include "render/BrushRenderer.h"

namespace tb::ui
{

void setPreviewStyle(render::BrushRenderer& brushRenderer)
{
  brushRenderer.setFaceColor(pref(Preferences::FaceColor));
  brushRenderer.setEdgeColor(pref(Preferences::SelectedEdgeColor));
  brushRenderer.setShowEdges(true);
  brushRenderer.setShowOccludedEdges(true);
  brushRenderer.setOccludedEdgeColor(RgbaF{
    pref(Preferences::SelectedEdgeColor).to<RgbF>(),
    pref(Preferences::OccludedSelectedEdgeAlpha)});
  brushRenderer.setTint(true);
  brushRenderer.setTintColor(pref(Preferences::SelectedFaceColor));
}

} // namespace tb::ui
