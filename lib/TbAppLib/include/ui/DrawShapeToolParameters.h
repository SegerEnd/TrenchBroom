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

#pragma once

#include "base/Notifier.h"
#include "mdl/CircleShape.h"
#include "mdl/RockFormation.h"
#include "mdl/RoofType.h"

#include "vm/util.h"

#include <cstdint>
#include <limits>
#include <optional>

namespace tb::ui
{

class DrawShapeToolParameters
{
public:
  enum class StairDirection
  {
    PosX,
    NegX,
    PosY,
    NegY,
  };

  static constexpr auto MaxRockSeed = uint32_t(std::numeric_limits<int>::max());

private:
  // For axis aligned shapes
  vm::axis::type m_axis = vm::axis::z;

  // For circular shapes
  mdl::CircleShape m_circleShape = mdl::EdgeAlignedCircle{8};

  // For hollow shapes
  bool m_hollow = false;
  double m_thickness = 16.0;

  // For arch shapes
  bool m_createSpandrel = false;

  // For UV sphere
  size_t m_numRings = 8;

  // For ICO sphere
  size_t m_accuracy = 1;

  // For stair shapes
  double m_stepHeight = 16.0;
  StairDirection m_stairDirection = StairDirection::PosX;

  // For roof shapes
  mdl::RoofType m_roofType = mdl::RoofType::Gable;
  std::optional<StairDirection> m_roofDirection;
  bool m_hollowRoof = true;
  double m_roofPitch = 1.0;
  double m_roofOverhang = 0.0;
  double m_roofRim = 32.0;

  // For rock shapes
  mdl::RockType m_rockType = mdl::RockType::Boulder;
  double m_rockDetail = 0.5;
  uint32_t m_rockSeed = 0;
  bool m_incrementRockSeed = false;

public:
  Notifier<> parametersDidChangeNotifier;

  vm::axis::type axis() const;
  void setAxis(vm::axis::type axis);

  const mdl::CircleShape& circleShape() const;
  void setCircleShape(mdl::CircleShape circleShape);

  bool hollow() const;
  void setHollow(bool hollow);

  double thickness() const;
  void setThickness(double thickness);

  bool createSpandrel() const;
  void setCreateSpandrel(bool createSpandrel);

  size_t numRings() const;
  void setNumRings(size_t numRings);

  size_t accuracy() const;
  void setAccuracy(size_t accuracy);

  double stepHeight() const;
  void setStepHeight(double stepHeight);

  StairDirection stairDirection() const;
  void setStairDirection(StairDirection stairDirection);

  mdl::RoofType roofType() const;
  void setRoofType(mdl::RoofType roofType);

  /** If this isn't set, the ridge runs along the longer side of the roof. */
  std::optional<StairDirection> roofDirection() const;
  void setRoofDirection(std::optional<StairDirection> roofDirection);

  bool hollowRoof() const;
  void setHollowRoof(bool hollowRoof);

  /**
   * How steep a roof that is added to walls is: how many times as high above the eaves
   * its top is as it is far from them.
   */
  double roofPitch() const;
  void setRoofPitch(double roofPitch);

  /** How far the eaves of a roof stick out past its walls. */
  double roofOverhang() const;
  void setRoofOverhang(double roofOverhang);

  /** How high the rim around a flat roof that is added to walls is. */
  double roofRim() const;
  void setRoofRim(double roofRim);

  mdl::RockType rockType() const;
  void setRockType(mdl::RockType rockType);

  double rockDetail() const;
  void setRockDetail(double rockDetail);

  uint32_t rockSeed() const;
  void setRockSeed(uint32_t rockSeed);

  bool incrementRockSeed() const;
  void setIncrementRockSeed(bool incrementRockSeed);
};

} // namespace tb::ui
