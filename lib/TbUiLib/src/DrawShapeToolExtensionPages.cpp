/*
 Copyright (C) 2023 Kristian Duske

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

#include "ui/DrawShapeToolExtensionPages.h"

#include <QBoxLayout>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QToolButton>

#include "mdl/RockFormation.h"
#include "mdl/RoofType.h"
#include "mdl/Selection.h"
#include "ui/BitmapButton.h"
#include "ui/DrawShapeToolExtension.h"
#include "ui/DrawShapeToolExtensionKind.h"
#include "ui/DrawShapeToolExtensions.h"
#include "ui/DrawShapeToolParameters.h"
#include "ui/ViewConstants.h"

#include "kd/ranges/to.h"

#include "vm/scalar.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <ranges>

namespace tb::ui
{

namespace
{

using StairDirection = DrawShapeToolParameters::StairDirection;
using RockType = mdl::RockType;

QString rockTypeName(const RockType type)
{
  switch (type)
  {
  case RockType::Boulder:
    return QObject::tr("Boulder");
  case RockType::Shelf:
    return QObject::tr("Shelf");
  case RockType::Strata:
    return QObject::tr("Strata");
  case RockType::Crag:
    return QObject::tr("Crag");
  case RockType::Crystal:
    return QObject::tr("Crystal");
  case RockType::Columns:
    return QObject::tr("Columns");
  case RockType::Basalt:
    return QObject::tr("Basalt");
  case RockType::Cluster:
    return QObject::tr("Cluster");
  }

  return {};
}

size_t rockTypeToIndex(const RockType type)
{
  return size_t(std::ranges::find(mdl::RockTypes, type) - mdl::RockTypes.begin());
}

constexpr RockType indexToRockType(const size_t index)
{
  return mdl::RockTypes[std::min(index, mdl::RockTypes.size() - 1u)];
}

QString roofTypeName(const mdl::RoofType type)
{
  switch (type)
  {
  case mdl::RoofType::Gable:
    return QObject::tr("Gable");
  case mdl::RoofType::Hip:
    return QObject::tr("Hip");
  case mdl::RoofType::Shed:
    return QObject::tr("Shed");
  case mdl::RoofType::Gambrel:
    return QObject::tr("Gambrel");
  case mdl::RoofType::Mansard:
    return QObject::tr("Mansard");
  case mdl::RoofType::Barrel:
    return QObject::tr("Barrel");
  case mdl::RoofType::Dome:
    return QObject::tr("Dome");
  case mdl::RoofType::Flat:
    return QObject::tr("Flat");
  }

  return {};
}

size_t stairDirectionToIndex(const StairDirection direction)
{
  switch (direction)
  {
  case StairDirection::PosX:
    return 0u;
  case StairDirection::NegX:
    return 1u;
  case StairDirection::PosY:
    return 2u;
  case StairDirection::NegY:
    return 3u;
  }

  return 0u;
}

constexpr StairDirection indexToStairDirection(const size_t index)
{
  constexpr auto directions = std::array{
    StairDirection::PosX,
    StairDirection::NegX,
    StairDirection::PosY,
    StairDirection::NegY};
  return directions[std::min(index, directions.size() - 1u)];
}

DrawShapeToolExtensionPage* createExtensionPage(
  const DrawShapeToolExtensionKind kind,
  MapDocument& document,
  DrawShapeToolParameters& parameters,
  QWidget* parent)
{
  switch (kind)
  {
  case DrawShapeToolExtensionKind::Cuboid:
    return new DrawShapeToolExtensionPage{parent};
  case DrawShapeToolExtensionKind::Stairs:
    return new DrawShapeToolStairsExtensionPage{document, parameters, parent};
  case DrawShapeToolExtensionKind::Arch:
    return new DrawShapeToolArchShapeExtensionPage{document, parameters, parent};
  case DrawShapeToolExtensionKind::Roof:
    return new DrawShapeToolRoofShapeExtensionPage{document, parameters, parent};
  case DrawShapeToolExtensionKind::Cylinder:
    return new DrawShapeToolCylinderShapeExtensionPage{document, parameters, parent};
  case DrawShapeToolExtensionKind::Cone:
    return new DrawShapeToolConeShapeExtensionPage{document, parameters, parent};
  case DrawShapeToolExtensionKind::UvSphere:
    return new DrawShapeToolUvSphereShapeExtensionPage{document, parameters, parent};
  case DrawShapeToolExtensionKind::IcoSphere:
    return new DrawShapeToolIcoSphereShapeExtensionPage{document, parameters, parent};
  case DrawShapeToolExtensionKind::Rock:
    return new DrawShapeToolRockShapeExtensionPage{document, parameters, parent};
  }

  return nullptr;
}

} // namespace

DrawShapeToolAxisAlignedShapeExtensionPage::DrawShapeToolAxisAlignedShapeExtensionPage(
  DrawShapeToolParameters& parameters, QWidget* parent)
  : DrawShapeToolExtensionPage{parent}
  , m_parameters{parameters}
{
  auto* axisLabel = new QLabel{tr("Axis: ")};
  auto* axisComboBox = new QComboBox{};
  axisComboBox->addItems({tr("X"), tr("Y"), tr("Z")});

  connect(
    axisComboBox,
    QOverload<int>::of(&QComboBox::currentIndexChanged),
    this,
    [&](const auto index) { m_parameters.setAxis(vm::axis::type(index)); });

  addWidget(axisLabel);
  addWidget(axisComboBox);

  m_notifierConnection += m_parameters.parametersDidChangeNotifier.connect(
    [=, this]() { axisComboBox->setCurrentIndex(int(m_parameters.axis())); });
}

DrawShapeToolCircularShapeExtensionPage::DrawShapeToolCircularShapeExtensionPage(
  DrawShapeToolParameters& parameters, QWidget* parent)
  : DrawShapeToolAxisAlignedShapeExtensionPage{parameters, parent}
  , m_parameters{parameters}
{
  auto* numSidesLabel = new QLabel{tr("Number of Sides: ")};
  auto* numSidesBox = new QSpinBox{};
  numSidesBox->setRange(3, 96);

  auto* precisionBox = new QComboBox{};
  precisionBox->addItems({"12", "24", "48", "96"});

  auto* numSidesWidget = new QStackedWidget{};
  numSidesWidget->addWidget(numSidesBox);
  numSidesWidget->addWidget(precisionBox);

  auto* edgeAlignedCircleButton =
    createBitmapToggleButton("CircleEdgeAligned.svg", tr("Align edge to bounding box"));
  edgeAlignedCircleButton->setIconSize({24, 24});
  edgeAlignedCircleButton->setObjectName("toolButton_withBorder");

  auto* vertexAlignedCircleButton = createBitmapToggleButton(
    "CircleVertexAligned.svg", tr("Align vertices to bounding box"));
  vertexAlignedCircleButton->setIconSize({24, 24});
  vertexAlignedCircleButton->setObjectName("toolButton_withBorder");

  auto* scalableCircleButton =
    createBitmapToggleButton("CircleScalable.svg", tr("Scalable circle shape"));
  scalableCircleButton->setIconSize({24, 24});
  scalableCircleButton->setObjectName("toolButton_withBorder");

  auto* radiusModeButtonGroup = new QButtonGroup{};
  radiusModeButtonGroup->addButton(edgeAlignedCircleButton);
  radiusModeButtonGroup->addButton(vertexAlignedCircleButton);
  radiusModeButtonGroup->addButton(scalableCircleButton);

  connect(
    numSidesBox,
    QOverload<int>::of(&QSpinBox::valueChanged),
    this,
    [&](const auto numSides) {
      m_parameters.setCircleShape(std::visit(
        kdl::overload(
          [&](const mdl::EdgeAlignedCircle&) -> mdl::CircleShape {
            return mdl::EdgeAlignedCircle{size_t(numSides)};
          },
          [&](const mdl::VertexAlignedCircle&) -> mdl::CircleShape {
            return mdl::VertexAlignedCircle{size_t(numSides)};
          },
          [&](const mdl::ScalableCircle& circleShape) -> mdl::CircleShape {
            return circleShape;
          }),
        m_parameters.circleShape()));
    });
  connect(
    precisionBox,
    QOverload<int>::of(&QComboBox::currentIndexChanged),
    this,
    [&](const auto precision) {
      m_parameters.setCircleShape(std::visit(
        kdl::overload(
          [&](const mdl::ScalableCircle&) -> mdl::CircleShape {
            return mdl::ScalableCircle{size_t(precision)};
          },
          [](const auto& circleShape) -> mdl::CircleShape { return circleShape; }),
        m_parameters.circleShape()));
    });
  connect(edgeAlignedCircleButton, &QToolButton::clicked, this, [=, this]() {
    m_parameters.setCircleShape(
      mdl::convertCircleShape<mdl::EdgeAlignedCircle>(m_parameters.circleShape()));
  });
  connect(vertexAlignedCircleButton, &QToolButton::clicked, this, [=, this]() {
    m_parameters.setCircleShape(
      mdl::convertCircleShape<mdl::VertexAlignedCircle>(m_parameters.circleShape()));
  });
  connect(scalableCircleButton, &QToolButton::clicked, this, [=, this]() {
    m_parameters.setCircleShape(
      mdl::convertCircleShape<mdl::ScalableCircle>(m_parameters.circleShape()));
  });

  addWidget(numSidesLabel);
  addWidget(numSidesWidget);
  addWidget(edgeAlignedCircleButton);
  addWidget(vertexAlignedCircleButton);
  addWidget(scalableCircleButton);

  m_notifierConnection += m_parameters.parametersDidChangeNotifier.connect([=, this]() {
    std::visit(
      kdl::overload(
        [&](const mdl::EdgeAlignedCircle& circleShape) {
          numSidesBox->setValue(int(circleShape.numSides));
          numSidesWidget->setCurrentWidget(numSidesBox);
        },
        [&](const mdl::VertexAlignedCircle& circleShape) {
          numSidesBox->setValue(int(circleShape.numSides));
          numSidesWidget->setCurrentWidget(numSidesBox);
        },
        [&](const mdl::ScalableCircle& circleShape) {
          precisionBox->setCurrentIndex(int(circleShape.precision));
          numSidesWidget->setCurrentWidget(precisionBox);
        }),
      m_parameters.circleShape());

    edgeAlignedCircleButton->setChecked(
      std::holds_alternative<mdl::EdgeAlignedCircle>(m_parameters.circleShape()));
    vertexAlignedCircleButton->setChecked(
      std::holds_alternative<mdl::VertexAlignedCircle>(m_parameters.circleShape()));
    scalableCircleButton->setChecked(
      std::holds_alternative<mdl::ScalableCircle>(m_parameters.circleShape()));
  });
}

DrawShapeToolCylinderShapeExtensionPage::DrawShapeToolCylinderShapeExtensionPage(
  MapDocument& document, DrawShapeToolParameters& parameters, QWidget* parent)
  : DrawShapeToolCircularShapeExtensionPage{parameters, parent}
  , m_parameters{parameters}
{
  auto* hollowCheckBox = new QCheckBox{tr("Hollow")};

  auto* thicknessLabel = new QLabel{tr("Thickness: ")};
  auto* thicknessBox = new QDoubleSpinBox{};
  thicknessBox->setEnabled(parameters.hollow());
  thicknessBox->setRange(1, 128);

  connect(hollowCheckBox, &QCheckBox::toggled, this, [&](const auto hollow) {
    m_parameters.setHollow(hollow);
  });
  connect(
    thicknessBox,
    QOverload<double>::of(&QDoubleSpinBox::valueChanged),
    this,
    [&](const auto thickness) { m_parameters.setThickness(thickness); });

  addWidget(hollowCheckBox);
  addWidget(thicknessLabel);
  addWidget(thicknessBox);
  addApplyButton(document);

  m_notifierConnection += m_parameters.parametersDidChangeNotifier.connect([=, this]() {
    hollowCheckBox->setChecked(m_parameters.hollow());
    thicknessBox->setEnabled(m_parameters.hollow());
    thicknessBox->setValue(m_parameters.thickness());
  });
}

DrawShapeToolConeShapeExtensionPage::DrawShapeToolConeShapeExtensionPage(
  MapDocument& document, DrawShapeToolParameters& parameters, QWidget* parent)
  : DrawShapeToolCircularShapeExtensionPage{parameters, parent}
  , m_parameters{parameters}
{
  addApplyButton(document);
}

DrawShapeToolIcoSphereShapeExtensionPage::DrawShapeToolIcoSphereShapeExtensionPage(
  MapDocument& document, DrawShapeToolParameters& parameters, QWidget* parent)
  : DrawShapeToolExtensionPage{parent}
  , m_parameters{parameters}
{
  auto* accuracyLabel = new QLabel{tr("Accuracy: ")};
  auto* accuracyBox = new QSpinBox{};
  accuracyBox->setRange(1, 4);

  connect(
    accuracyBox,
    QOverload<int>::of(&QSpinBox::valueChanged),
    this,
    [&](const auto accuracy) { m_parameters.setAccuracy(size_t(accuracy)); });

  addWidget(accuracyLabel);
  addWidget(accuracyBox);
  addApplyButton(document);

  m_notifierConnection += m_parameters.parametersDidChangeNotifier.connect(
    [=, this]() { accuracyBox->setValue(int(m_parameters.accuracy())); });
}

DrawShapeToolUvSphereShapeExtensionPage::DrawShapeToolUvSphereShapeExtensionPage(
  MapDocument& document, DrawShapeToolParameters& parameters, QWidget* parent)
  : DrawShapeToolCircularShapeExtensionPage{parameters, parent}
  , m_parameters{parameters}
{
  auto* numRingsLabel = new QLabel{tr("Number of Rings: ")};
  auto* numRingsBox = new QSpinBox{};
  numRingsBox->setRange(1, 256);

  auto* numRingsLayout = new QHBoxLayout{};
  numRingsLayout->setContentsMargins(QMargins{});
  numRingsLayout->setSpacing(LayoutConstants::MediumHMargin);
  numRingsLayout->addWidget(numRingsLabel);
  numRingsLayout->addWidget(numRingsBox);

  auto* numRingsWidget = new QWidget{};
  numRingsWidget->setLayout(numRingsLayout);

  connect(
    numRingsBox,
    QOverload<int>::of(&QSpinBox::valueChanged),
    this,
    [&](const auto numRings) { m_parameters.setNumRings(size_t(numRings)); });

  addWidget(numRingsWidget);
  addApplyButton(document);

  m_notifierConnection += m_parameters.parametersDidChangeNotifier.connect([=, this]() {
    numRingsWidget->setVisible(
      !std::holds_alternative<mdl::ScalableCircle>(m_parameters.circleShape()));
    numRingsBox->setValue(int(m_parameters.numRings()));
  });
}

DrawShapeToolStairsExtensionPage::DrawShapeToolStairsExtensionPage(
  MapDocument& document, DrawShapeToolParameters& parameters, QWidget* parent)
  : DrawShapeToolExtensionPage{parent}
  , m_parameters{parameters}
{
  auto* stepHeightLabel = new QLabel{tr("Step Height: ")};
  auto* stepHeightBox = new QDoubleSpinBox{};
  stepHeightBox->setRange(1.0, 1024.0);
  stepHeightBox->setDecimals(0);

  auto* directionLabel = new QLabel{tr("Direction: ")};
  auto* directionComboBox = new QComboBox{};
  directionComboBox->addItems({tr("+X"), tr("-X"), tr("+Y"), tr("-Y")});

  connect(
    stepHeightBox,
    QOverload<double>::of(&QDoubleSpinBox::valueChanged),
    this,
    [&](const auto stepHeight) { m_parameters.setStepHeight(stepHeight); });

  connect(
    directionComboBox,
    QOverload<int>::of(&QComboBox::currentIndexChanged),
    this,
    [&](const int index) {
      m_parameters.setStairDirection(indexToStairDirection(size_t(index)));
    });

  addWidget(stepHeightLabel);
  addWidget(stepHeightBox);
  addWidget(directionLabel);
  addWidget(directionComboBox);
  addApplyButton(document);

  m_notifierConnection += m_parameters.parametersDidChangeNotifier.connect([=, this]() {
    const auto direction = m_parameters.stairDirection();
    stepHeightBox->setValue(std::max(1.0, std::abs(m_parameters.stepHeight())));
    directionComboBox->setCurrentIndex(int(stairDirectionToIndex(direction)));
  });
}

DrawShapeToolArchShapeExtensionPage::DrawShapeToolArchShapeExtensionPage(
  MapDocument& document, DrawShapeToolParameters& parameters, QWidget* parent)
  : DrawShapeToolCircularShapeExtensionPage{parameters, parent}
  , m_parameters{parameters}
{
  auto* spandrelCheckBox = new QCheckBox{tr("Spandrel")};

  auto* thicknessLabel = new QLabel{tr("Thickness: ")};
  auto* thicknessBox = new QDoubleSpinBox{};
  thicknessBox->setRange(1, 1024);

  connect(spandrelCheckBox, &QCheckBox::toggled, this, [&](const auto createSpandrel) {
    m_parameters.setCreateSpandrel(createSpandrel);
  });
  connect(
    thicknessBox,
    QOverload<double>::of(&QDoubleSpinBox::valueChanged),
    this,
    [&](const auto thickness) { m_parameters.setThickness(thickness); });

  addWidget(spandrelCheckBox);
  addWidget(thicknessLabel);
  addWidget(thicknessBox);
  addApplyButton(document);

  m_notifierConnection += m_parameters.parametersDidChangeNotifier.connect([=, this]() {
    spandrelCheckBox->setChecked(m_parameters.createSpandrel());
    thicknessBox->setValue(m_parameters.thickness());
  });
}

DrawShapeToolRoofShapeExtensionPage::DrawShapeToolRoofShapeExtensionPage(
  MapDocument& document, DrawShapeToolParameters& parameters, QWidget* parent)
  : DrawShapeToolExtensionPage{parent}
  , m_parameters{parameters}
  , m_roofAdder{document, parameters}
{
  auto* typeBox = new QComboBox{};
  for (const auto type : mdl::RoofTypes)
  {
    typeBox->addItem(roofTypeName(type), int(type));
  }

  auto* directionLabel = new QLabel{tr("Direction: ")};
  auto* directionBox = new QComboBox{};
  directionBox->addItems({tr("Automatic"), tr("+X"), tr("-X"), tr("+Y"), tr("-Y")});
  directionBox->setToolTip(tr(
    "The direction in which the roof rises. By default, the ridge runs along the "
    "longer side."));
  directionLabel->setToolTip(directionBox->toolTip());

  auto* hollowCheckBox = new QCheckBox{tr("Hollow")};

  auto* thicknessLabel = new QLabel{tr("Thickness: ")};
  auto* thicknessBox = new QDoubleSpinBox{};
  thicknessBox->setRange(1, 128);

  auto* pitchLabel = new QLabel{tr("Pitch: ")};
  auto* pitchBox = new QComboBox{};
  // these keep the corners of a roof on the grid if its walls are on a grid of 8
  for (const auto rise : {4, 6, 8, 12, 16})
  {
    const auto pitch = rise / 8.0;
    pitchBox->addItem(
      QString{"%1:8 (%2°)"}.arg(rise).arg(std::round(vm::to_degrees(std::atan(pitch)))),
      pitch);
  }
  pitchBox->setToolTip(tr(
    "How steep a roof that is added to walls is: how much it rises for every 8 units "
    "it goes inward."));
  pitchLabel->setToolTip(pitchBox->toolTip());

  auto* overhangLabel = new QLabel{tr("Overhang: ")};
  auto* overhangBox = new QDoubleSpinBox{};
  overhangBox->setRange(0.0, 128.0);
  overhangBox->setDecimals(0);
  overhangBox->setSingleStep(8.0);
  overhangBox->setToolTip(tr("How far the eaves stick out past the walls."));
  overhangLabel->setToolTip(overhangBox->toolTip());

  auto* rimLabel = new QLabel{tr("Rim: ")};
  auto* rimBox = new QDoubleSpinBox{};
  rimBox->setRange(0.0, 256.0);
  rimBox->setDecimals(0);
  rimBox->setSingleStep(8.0);
  rimBox->setToolTip(
    tr("How high the rim around a flat roof that is added to walls is."));
  rimLabel->setToolTip(rimBox->toolTip());

  connect(
    typeBox,
    QOverload<int>::of(&QComboBox::currentIndexChanged),
    this,
    [=, this](const int index) {
      m_parameters.setRoofType(mdl::RoofType(typeBox->itemData(index).toInt()));
    });
  connect(
    directionBox,
    QOverload<int>::of(&QComboBox::currentIndexChanged),
    this,
    [&](const int index) {
      m_parameters.setRoofDirection(
        index > 0 ? std::optional{indexToStairDirection(size_t(index - 1))}
                  : std::nullopt);
    });
  connect(hollowCheckBox, &QCheckBox::toggled, this, [&](const auto hollow) {
    m_parameters.setHollowRoof(hollow);
  });
  connect(
    thicknessBox,
    QOverload<double>::of(&QDoubleSpinBox::valueChanged),
    this,
    [&](const auto thickness) { m_parameters.setThickness(thickness); });
  connect(
    pitchBox,
    QOverload<int>::of(&QComboBox::currentIndexChanged),
    this,
    [=, this](const int index) {
      m_parameters.setRoofPitch(pitchBox->itemData(index).toDouble());
    });
  connect(
    overhangBox,
    QOverload<double>::of(&QDoubleSpinBox::valueChanged),
    this,
    [&](const auto overhang) { m_parameters.setRoofOverhang(overhang); });
  connect(
    rimBox,
    QOverload<double>::of(&QDoubleSpinBox::valueChanged),
    this,
    [&](const auto rim) { m_parameters.setRoofRim(rim); });

  addWidget(typeBox);
  addWidget(directionLabel);
  addWidget(directionBox);
  addWidget(hollowCheckBox);
  addWidget(thicknessLabel);
  addWidget(thicknessBox);
  addWidget(pitchLabel);
  addWidget(pitchBox);
  addWidget(overhangLabel);
  addWidget(overhangBox);
  addWidget(rimLabel);
  addWidget(rimBox);

  // walls in a group count, too
  auto* addRoofButton = addButton(document, tr("Add Roof"), [](const auto& selection) {
    return !selection.allBrushes().empty();
  });
  addRoofButton->setToolTip(tr(
    "Puts a roof on top of the selected walls. While the roof stays selected, it "
    "changes with the options."));
  connect(addRoofButton, &QPushButton::clicked, this, [&]() { m_roofAdder.addRoof(); });

  addApplyButton(document);

  m_notifierConnection += m_parameters.parametersDidChangeNotifier.connect([=, this]() {
    const auto type = m_parameters.roofType();
    const auto direction = m_parameters.roofDirection();
    typeBox->setCurrentIndex(typeBox->findData(int(type)));
    directionBox->setCurrentIndex(
      direction ? int(stairDirectionToIndex(*direction)) + 1 : 0);
    const auto isFlat = type == mdl::RoofType::Flat;
    directionLabel->setEnabled(!mdl::risesFromAllSides(type));
    directionBox->setEnabled(!mdl::risesFromAllSides(type));
    // a flat roof is always a slab
    hollowCheckBox->setEnabled(!isFlat);
    hollowCheckBox->setChecked(m_parameters.hollowRoof());
    thicknessBox->setEnabled(m_parameters.hollowRoof() || isFlat);
    thicknessBox->setValue(m_parameters.thickness());
    // a flat roof has a rim where other roofs have a pitch
    pitchLabel->setVisible(!isFlat);
    pitchBox->setVisible(!isFlat);
    pitchBox->setCurrentIndex(pitchBox->findData(m_parameters.roofPitch()));
    overhangBox->setValue(m_parameters.roofOverhang());
    rimLabel->setVisible(isFlat);
    rimBox->setVisible(isFlat);
    rimBox->setValue(m_parameters.roofRim());
  });
}

DrawShapeToolRockShapeExtensionPage::DrawShapeToolRockShapeExtensionPage(
  MapDocument& document, DrawShapeToolParameters& parameters, QWidget* parent)
  : DrawShapeToolExtensionPage{parent}
  , m_parameters{parameters}
{
  auto* typeBox = new QComboBox{};
  for (const auto type : mdl::RockTypes)
  {
    typeBox->addItem(rockTypeName(type));
  }

  auto* detailLabel = new QLabel{tr("Detail: ")};
  auto* detailSlider = new QSlider{Qt::Horizontal};
  detailSlider->setRange(0, 100);
  detailSlider->setTickPosition(QSlider::TicksBelow);
  detailSlider->setAttribute(Qt::WA_LayoutUsesWidgetRect);
  detailSlider->setMinimumWidth(150);
  detailSlider->setToolTip(
    tr("Controls how complex the rock is. Depending on the type, this is the number of "
       "faces, layers or pieces. Larger shapes get more of them at the same setting."));
  detailLabel->setToolTip(detailSlider->toolTip());

  auto* seedLabel = new QLabel{tr("Seed: ")};
  auto* seedBox = new QSpinBox{};
  seedBox->setRange(0, int(DrawShapeToolParameters::MaxRockSeed));
  auto* randomSeedButton = createBitmapButton("Randomize.svg", tr("Set a random seed"));

  auto* incrementSeedButton = createBitmapToggleButton(
    "Auto_Inc.svg", tr("Increment the seed automatically every time a rock is created."));

  connect(
    typeBox,
    QOverload<int>::of(&QComboBox::currentIndexChanged),
    this,
    [&](const int index) { m_parameters.setRockType(indexToRockType(size_t(index))); });
  connect(detailSlider, &QSlider::valueChanged, this, [&](const auto detail) {
    m_parameters.setRockDetail(double(detail) / 100.0);
  });
  connect(
    seedBox, QOverload<int>::of(&QSpinBox::valueChanged), this, [&](const auto seed) {
      m_parameters.setRockSeed(uint32_t(seed));
    });
  connect(randomSeedButton, &QToolButton::clicked, this, [&]() {
    m_parameters.setRockSeed(
      QRandomGenerator::global()->bounded(DrawShapeToolParameters::MaxRockSeed + 1));
  });
  connect(
    incrementSeedButton, &QToolButton::toggled, this, [&](const auto incrementRockSeed) {
      m_parameters.setIncrementRockSeed(incrementRockSeed);
    });

  addWidget(typeBox);
  addWidget(detailLabel);
  addWidget(detailSlider);
  addWidget(seedLabel);
  addWidget(seedBox);
  addWidget(randomSeedButton);
  addWidget(incrementSeedButton);
  addApplyButton(document);

  m_notifierConnection += m_parameters.parametersDidChangeNotifier.connect([=, this]() {
    typeBox->setCurrentIndex(int(rockTypeToIndex(m_parameters.rockType())));
    detailSlider->setValue(int(std::lround(m_parameters.rockDetail() * 100.0)));
    seedBox->setValue(int(m_parameters.rockSeed()));
    incrementSeedButton->setChecked(m_parameters.incrementRockSeed());
  });
}

std::vector<DrawShapeToolExtensionPage*> createDrawShapeToolExtensionPages(
  MapDocument& document, DrawShapeToolParameters& parameters, QWidget* parent)
{
  auto result = DrawShapeToolExtensionKinds | std::views::transform([&](const auto kind) {
                  return createExtensionPage(kind, document, parameters, parent);
                })
                | kdl::ranges::to<std::vector>();

  // update all pages to reflect the current parameter values
  parameters.parametersDidChangeNotifier();

  return result;
}

} // namespace tb::ui
