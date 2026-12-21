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

#include "ui/DropAnimation.h"

#include <QApplication>
#include <QEvent>

#include "mdl/Map.h"
#include "mdl/Map_Drop.h"
#include "mdl/TransactionScope.h"

#include <utility>

namespace tb::ui
{
namespace
{

double duration(const std::vector<mdl::DropFrame>& frames)
{
  return 1000.0 * double(frames.size()) / double(mdl::DropFramesPerSecond);
}

} // namespace

const Animation::Type DropAnimation::AnimationType = Animation::freeType();

DropAnimation::DropAnimation(mdl::Map& map, std::vector<mdl::DropFrame> frames)
  : Animation{AnimationType, Curve::Flat, duration(frames)}
  , m_map{map}
  , m_frames{std::move(frames)}
{
  m_map.startTransaction("Drop Objects", mdl::TransactionScope::LongRunning);
  qApp->installEventFilter(this);
}

bool DropAnimation::eventFilter(QObject* watched, QEvent* event)
{
  switch (event->type())
  {
  case QEvent::ShortcutOverride: // comes before a keyboard shortcut takes effect
  case QEvent::KeyPress:
  case QEvent::MouseButtonPress:
  case QEvent::MouseButtonDblClick:
  case QEvent::Wheel: // can change the values of input fields
  case QEvent::Close:
    finish();
    break;
  default:
    break;
  }
  return QObject::eventFilter(watched, event);
}

void DropAnimation::doUpdate(const double progress)
{
  if (progress >= 1.0)
  {
    finish();
  }
  else if (!m_finished)
  {
    showFrame(size_t(progress * double(m_frames.size())));
  }
}

void DropAnimation::showFrame(const size_t frame)
{
  m_map.rollbackTransaction();
  mdl::applyDropFrame(m_map, m_frames[frame]);
}

void DropAnimation::finish()
{
  if (!m_finished)
  {
    m_finished = true;
    qApp->removeEventFilter(this);
    showFrame(m_frames.size() - 1);
    m_map.commitTransaction();
  }
}

} // namespace tb::ui
