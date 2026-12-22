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

#include <array>

namespace tb::mdl
{

enum class RoofType
{
  /** Two slopes that meet at a ridge, with a triangular wall at each end. */
  Gable,
  /** Slopes on all four sides. */
  Hip,
  /** A single slope. */
  Shed,
  /** A gable roof whose slopes are steep at the bottom and flat at the top. */
  Gambrel,
  /** A hip roof whose slopes are almost upright at the bottom and flat at the top. */
  Mansard,
  /** A gable roof that is curved like a quarter circle on each side. */
  Barrel,
  /** A hip roof that is curved like a quarter circle on each side. */
  Dome,
  /** A level roof, with a rim around it if it is hollow. */
  Flat,
};

inline constexpr auto RoofTypes = std::array{
  RoofType::Gable,
  RoofType::Hip,
  RoofType::Shed,
  RoofType::Gambrel,
  RoofType::Mansard,
  RoofType::Barrel,
  RoofType::Dome,
  RoofType::Flat,
};

/** Whether the roof rises from every side, so that its direction doesn't matter. */
constexpr bool risesFromAllSides(const RoofType type)
{
  return type == RoofType::Hip || type == RoofType::Mansard || type == RoofType::Dome
         || type == RoofType::Flat;
}

} // namespace tb::mdl
