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

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QWidget>

#include "mdl/BrushBuilder.h"
#include "mdl/BrushNode.h"
#include "mdl/LayerNode.h" // IWYU pragma: keep
#include "mdl/Map.h"
#include "mdl/Map_Drop.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/WorldNode.h"
#include "ui/DropAnimation.h"
#include "ui/MapDocument.h"
#include "ui/MapDocumentFixture.h"

#include "kd/result.h"

#include "vm/bbox.h"

#include <memory>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{

TEST_CASE("DropAnimation")
{
  auto fixture = MapDocumentFixture{};
  auto& map = fixture.create().map();

  const auto addCuboid = [&](const vm::bbox3d& bounds) {
    const auto builder =
      mdl::BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
    return addNode(
      map,
      parentForNodes(map),
      std::make_unique<mdl::BrushNode>(
        builder.createCuboid(bounds, "material") | kdl::value()));
  };

  addCuboid({{-512, -512, -16}, {512, 512, 0}});
  const auto* cube = addCuboid({{-32, -32, 100}, {32, 32, 164}});
  selectNodes(map, {map.worldNode().defaultLayer()->children().back()});

  const auto height = [&]() { return cube->logicalBounds().min.z(); };

  auto frames = mdl::simulateDrop(map);
  const auto duration = 1000.0 * double(frames.size()) / mdl::DropFramesPerSecond;
  auto animation = DropAnimation{map, std::move(frames)};

  CHECK(!animation.step(duration / 2.0));
  animation.update();
  CHECK(height() > 1.0);
  CHECK(height() < 99.0);

  SECTION("The object ends up on the floor")
  {
    CHECK(animation.step(duration));
    animation.update();
  }

  SECTION("Any input finishes the fall")
  {
    auto widget = QWidget{};
    SECTION("key press")
    {
      auto event = QKeyEvent{QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier};
      QApplication::sendEvent(&widget, &event);
    }
    SECTION("mouse click")
    {
      auto event = QMouseEvent{
        QEvent::MouseButtonPress,
        QPointF{},
        QPointF{},
        Qt::LeftButton,
        Qt::LeftButton,
        Qt::NoModifier};
      QApplication::sendEvent(&widget, &event);
    }
    SECTION("scrolling")
    {
      auto event = QWheelEvent{
        QPointF{},
        QPointF{},
        QPoint{},
        QPoint{0, 120},
        Qt::NoButton,
        Qt::NoModifier,
        Qt::NoScrollPhase,
        false};
      QApplication::sendEvent(&widget, &event);
    }
    CHECK(height() == 0.0);

    // the remaining updates don't change the map anymore
    CHECK(!animation.step(1.0));
    animation.update();
  }

  CHECK(height() == 0.0);

  // the whole fall is one undo step
  map.undoCommand();
  CHECK(height() == 100.0);
}

} // namespace tb::ui
