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

#include <QAbstractButton>
#include <QApplication>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QSlider>

#include "mdl/BrushBuilder.h"
#include "mdl/BrushNode.h"
#include "mdl/EditorContext.h"
#include "mdl/LayerNode.h" // IWYU pragma: keep
#include "mdl/Map.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/WorldNode.h"
#include "ui/MapDocument.h"
#include "ui/MapDocumentFixture.h"
#include "ui/ShatterTool.h"
#include "ui/ShatterToolPage.h"

#include "kd/result.h"

#include "vm/bbox.h"

#include <cstdlib>
#include <memory>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{
namespace
{

void sendMouseEvent(QWidget& widget, const QEvent::Type type, const double x)
{
  const auto position = QPointF{x, widget.height() / 2.0};
  const auto button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
  const auto buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
  auto event = QMouseEvent{
    type, position, widget.mapToGlobal(position), button, buttons, Qt::NoModifier};
  QApplication::sendEvent(&widget, &event);
}

void processEvents(const int milliseconds)
{
  auto timer = QElapsedTimer{};
  timer.start();
  while (timer.elapsed() < milliseconds)
  {
    QApplication::processEvents();
  }
}

} // namespace

TEST_CASE("ShatterToolPage")
{
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto& map = document.map();

  auto builder = mdl::BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
  auto* brushNode = mdl::addNode(
    map,
    *map.editorContext().currentLayer(),
    std::make_unique<mdl::BrushNode>(
      builder.createCuboid(vm::bbox3d{32.0}, "material") | kdl::value()));
  mdl::selectNodes(map, {brushNode});

  auto tool = ShatterTool{document};
  auto page = ShatterToolPage{tool};
  auto* dropButton = page.findChild<QAbstractButton*>("ShatterToolPage_DropButton");
  auto* settleButton = page.findChild<QAbstractButton*>("ShatterToolPage_SettleButton");
  auto* slider = page.findChild<QSlider*>();
  REQUIRE(dropButton != nullptr);
  REQUIRE(settleButton != nullptr);
  REQUIRE(slider != nullptr);

  page.resize(800, 40);
  page.show();
  REQUIRE(tool.activate());
  CHECK(!slider->isEnabled());

  dropButton->click();
  REQUIRE(slider->isEnabled());
  REQUIRE(slider->maximum() > 100);

  SECTION("dropping plays the fall")
  {
    processEvents(100);
    CHECK(slider->value() > 0);
  }

  SECTION("settling shows the end of the fall right away")
  {
    settleButton->click();
    CHECK(slider->value() == slider->maximum());

    // also stops the playback
    slider->setValue(0);
    processEvents(100);
    CHECK(slider->value() == 0);
  }

  SECTION("the slider follows the mouse and stays where it is released")
  {
    sendMouseEvent(*slider, QEvent::MouseButtonPress, slider->width() / 2.0);
    CHECK(std::abs(slider->value() - slider->maximum() / 2) <= 1);

    sendMouseEvent(*slider, QEvent::MouseMove, slider->width());
    CHECK(slider->value() == slider->maximum());

    sendMouseEvent(*slider, QEvent::MouseMove, 0.0);
    CHECK(slider->value() == 0);

    sendMouseEvent(*slider, QEvent::MouseButtonRelease, 0.0);
    CHECK(!slider->isSliderDown());

    processEvents(100);
    CHECK(slider->value() == 0);
  }

  SECTION("moving the slider without the mouse stops the playback")
  {
    slider->triggerAction(QSlider::SliderSingleStepAdd);
    const auto value = slider->value();

    processEvents(100);
    CHECK(slider->value() == value);
  }
}

} // namespace tb::ui
