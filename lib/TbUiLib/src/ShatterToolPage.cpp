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


#include "ui/ShatterToolPage.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStyle>
#include <QTimer>
#include <QToolButton>

#include "base/PreferenceManager.h"
#include "mdl/ObjectDrop.h"
#include "prefs/Preferences.h"
#include "ui/BitmapButton.h"
#include "ui/BorderLine.h"
#include "ui/MapViewBase.h"
#include "ui/ShatterTool.h"
#include "ui/ViewConstants.h"

#include <algorithm>

namespace tb::ui
{
namespace
{

/** Jumps to the mouse when clicked, since a handle that is moving is hard to grab. */
class TimeSlider : public QSlider
{
public:
  using QSlider::QSlider;

private:
  void mousePressEvent(QMouseEvent* event) override
  {
    setSliderDown(true);
    mouseMoveEvent(event);
  }

  void mouseMoveEvent(QMouseEvent* event) override
  {
    const auto handleWidth = style()->pixelMetric(QStyle::PM_SliderLength, nullptr, this);
    setValue(QStyle::sliderValueFromPosition(
      minimum(),
      maximum(),
      int(event->position().x()) - handleWidth / 2,
      width() - handleWidth));
  }

  void mouseReleaseEvent(QMouseEvent*) override { setSliderDown(false); }
};

} // namespace

ShatterToolPage::ShatterToolPage(ShatterTool& tool, QWidget* parent)
  : QWidget{parent}
  , m_tool{tool}
{
  createGui();

  m_notifierConnection +=
    m_tool.framesDidChangeNotifier.connect(this, &ShatterToolPage::framesDidChange);
  m_notifierConnection +=
    PreferenceManager::instance().preferenceDidChangeNotifier.connect(
      this, &ShatterToolPage::preferenceDidChange);
}

void ShatterToolPage::createGui()
{
  m_groupButton = createBitmapToggleButton("Group.svg", tr("Group the pieces"));
  m_groupButton->setChecked(pref(Preferences::GroupBrushesCreatedByTools));
  connect(m_groupButton, &QToolButton::toggled, this, [](const auto groupCreatedBrushes) {
    setPref(Preferences::GroupBrushesCreatedByTools, groupCreatedBrushes);
  });

  const auto& parameters = m_tool.parameters();
  const auto createSpinBox = [&](const int max, const int value, const QString& toolTip) {
    auto* spinBox = new QSpinBox{};
    spinBox->setMaximum(max);
    spinBox->setValue(value);
    spinBox->setToolTip(toolTip);
    connect(
      spinBox,
      QOverload<int>::of(&QSpinBox::valueChanged),
      this,
      &ShatterToolPage::parametersChanged);
    return spinBox;
  };

  m_pieceCount = createSpinBox(
    128,
    int(parameters.pieceCount),
    tr("Number of pieces per brush; choose 1 to drop the brushes without breaking them"));
  m_pieceCount->setMinimum(1);
  m_seed = createSpinBox(
    9999, int(parameters.seed), tr("Each seed breaks the brushes in a different way"));
  m_pushSpeed = createSpinBox(
    2000,
    int(parameters.pushSpeed),
    tr("How fast the pieces fly away from the impact, in units per second"));
  m_pushSpeed->setSingleStep(50);

  // tool buttons leave more space for the slider than push buttons
  auto* dropButton = new QToolButton{};
  dropButton->setText(tr("Drop"));
  dropButton->setToolTip(tr("Let the pieces fall"));
  dropButton->setObjectName("ShatterToolPage_DropButton");
  connect(dropButton, &QAbstractButton::clicked, this, &ShatterToolPage::dropClicked);

  auto* settleButton = new QToolButton{};
  settleButton->setText(tr("Settle"));
  settleButton->setToolTip(tr("Show where the pieces end up without playing the fall"));
  settleButton->setObjectName("ShatterToolPage_SettleButton");
  connect(settleButton, &QAbstractButton::clicked, this, &ShatterToolPage::settleClicked);

  m_time = new TimeSlider{Qt::Horizontal};
  m_time->setToolTip(tr("Pick the moment of the fall to keep"));
  m_time->setEnabled(false);
  connect(m_time, &QSlider::valueChanged, this, [&](const int value) {
    m_tool.setFrame(size_t(value));
  });

  m_playTimer = new QTimer{this};
  m_playTimer->setTimerType(Qt::PreciseTimer);
  m_playTimer->setInterval(1000 / mdl::DropFramesPerSecond);
  connect(m_playTimer, &QTimer::timeout, this, [&]() {
    m_time->setValue(m_time->value() + 1);
    if (m_time->value() == m_time->maximum())
    {
      m_playTimer->stop();
    }
  });
  connect(m_time, &QSlider::sliderPressed, m_playTimer, &QTimer::stop);
  connect(m_time, &QSlider::actionTriggered, m_playTimer, &QTimer::stop);
  connect(m_time, &QSlider::sliderReleased, this, &ShatterToolPage::focusMapView);

  auto* layout = new QHBoxLayout{};
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(LayoutConstants::MediumHMargin);

  layout->addWidget(m_groupButton, 0, Qt::AlignVCenter);
  layout->addWidget(new BorderLine{BorderLine::Direction::Vertical}, 0);
  layout->addWidget(new QLabel{tr("Pieces")}, 0, Qt::AlignVCenter);
  layout->addWidget(m_pieceCount, 0, Qt::AlignVCenter);
  layout->addWidget(new QLabel{tr("Seed")}, 0, Qt::AlignVCenter);
  layout->addWidget(m_seed, 0, Qt::AlignVCenter);
  layout->addWidget(new BorderLine{BorderLine::Direction::Vertical}, 0);
  layout->addWidget(new QLabel{tr("Push")}, 0, Qt::AlignVCenter);
  layout->addWidget(m_pushSpeed, 0, Qt::AlignVCenter);
  layout->addWidget(dropButton, 0, Qt::AlignVCenter);
  layout->addWidget(settleButton, 0, Qt::AlignVCenter);
  layout->addWidget(m_time, 1, Qt::AlignVCenter);

  setLayout(layout);
}

void ShatterToolPage::parametersChanged()
{
  m_tool.setParameters({
    size_t(m_pieceCount->value()),
    uint32_t(m_seed->value()),
    double(m_pushSpeed->value()),
  });
}

void ShatterToolPage::dropClicked()
{
  m_tool.drop();
  if (m_time->isEnabled())
  {
    m_playTimer->start();
  }
  focusMapView();
}

void ShatterToolPage::settleClicked()
{
  m_tool.drop();
  m_time->setValue(m_time->maximum());
  focusMapView();
}

void ShatterToolPage::focusMapView()
{
  // the keys to apply or cancel only work while a map view has the focus
  const auto mapViews = window()->findChildren<MapViewBase*>();
  const auto visibleView = std::ranges::find_if(mapViews, &QWidget::isVisible);
  if (visibleView != mapViews.end())
  {
    (*visibleView)->setFocus();
  }
}

void ShatterToolPage::framesDidChange()
{
  m_playTimer->stop();

  const auto blocker = QSignalBlocker{m_time};
  m_time->setMaximum(std::max(1, int(m_tool.frameCount())) - 1);
  m_time->setValue(0);
  m_time->setEnabled(m_tool.frameCount() > 1);
}

void ShatterToolPage::preferenceDidChange(const std::filesystem::path& path)
{
  if (path == Preferences::GroupBrushesCreatedByTools.path)
  {
    m_groupButton->setChecked(pref(Preferences::GroupBrushesCreatedByTools));
  }
}

} // namespace tb::ui
