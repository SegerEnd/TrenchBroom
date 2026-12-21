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

#include <QObject>

#include "mdl/ObjectDrop.h"
#include "ui/Animation.h"

#include <vector>

namespace tb::mdl
{
class Map;
} // namespace tb::mdl

namespace tb::ui
{

/**
 * Plays the fall of the selected objects and leaves them where they come to rest.
 *
 * While it plays, the map has an open transaction, and nothing else must change the map.
 * Therefore, any key press, click or scrolling finishes the fall before it takes effect.
 */
class DropAnimation : public QObject, public Animation
{
private:
  static const Type AnimationType;

  mdl::Map& m_map;
  std::vector<mdl::DropFrame> m_frames;
  bool m_finished = false;

public:
  DropAnimation(mdl::Map& map, std::vector<mdl::DropFrame> frames);

  bool eventFilter(QObject* watched, QEvent* event) override;

private:
  void doUpdate(double progress) override;
  void showFrame(size_t frame);
  void finish();
};

} // namespace tb::ui
