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

#include <QWidget>

#include "base/NotifierConnection.h"

#include <filesystem>

class QSlider;
class QSpinBox;
class QTimer;
class QToolButton;

namespace tb::ui
{
class ShatterTool;

class ShatterToolPage : public QWidget
{
  Q_OBJECT
private:
  ShatterTool& m_tool;

  QToolButton* m_groupButton = nullptr;
  QSpinBox* m_pieceCount = nullptr;
  QSpinBox* m_seed = nullptr;
  QSpinBox* m_pushSpeed = nullptr;
  QSlider* m_time = nullptr;
  QTimer* m_playTimer = nullptr;

  NotifierConnection m_notifierConnection;

public:
  explicit ShatterToolPage(ShatterTool& tool, QWidget* parent = nullptr);

private:
  void createGui();

  void parametersChanged();
  void dropClicked();
  void settleClicked();
  void focusMapView();
  void framesDidChange();
  void preferenceDidChange(const std::filesystem::path& path);
};

} // namespace tb::ui
