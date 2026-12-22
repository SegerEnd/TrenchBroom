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

#include "base/NotifierConnection.h"
#include "base/Result.h"
#include "mdl/BrushBuilder.h"
#include "mdl/Map_Brushes.h"
#include "mdl/RoofShape.h"
#include "ui/DrawShapeToolExtension.h"

#include <vector>

namespace tb::mdl
{
class Node;
}

namespace tb::ui
{
class DrawShapeToolParameters;
class MapDocument;

class DrawShapeToolCuboidExtension : public DrawShapeToolExtension
{
public:
  explicit DrawShapeToolCuboidExtension(MapDocument& document);

  const std::string& name() const override;
  const std::filesystem::path& iconPath() const override;
  Result<std::vector<mdl::Brush>> createBrushes(
    const vm::bbox3d& bounds, const DrawShapeToolParameters& parameters) const override;
};

class DrawShapeToolCylinderExtension : public DrawShapeToolExtension
{
public:
  explicit DrawShapeToolCylinderExtension(MapDocument& document);

  const std::string& name() const override;
  const std::filesystem::path& iconPath() const override;
  Result<std::vector<mdl::Brush>> createBrushes(
    const vm::bbox3d& bounds, const DrawShapeToolParameters& parameters) const override;
};

class DrawShapeToolConeExtension : public DrawShapeToolExtension
{
public:
  explicit DrawShapeToolConeExtension(MapDocument& document);

  const std::string& name() const override;
  const std::filesystem::path& iconPath() const override;
  Result<std::vector<mdl::Brush>> createBrushes(
    const vm::bbox3d& bounds, const DrawShapeToolParameters& parameters) const override;
};

class DrawShapeToolIcoSphereExtension : public DrawShapeToolExtension
{
public:
  explicit DrawShapeToolIcoSphereExtension(MapDocument& document);

  const std::string& name() const override;
  const std::filesystem::path& iconPath() const override;
  Result<std::vector<mdl::Brush>> createBrushes(
    const vm::bbox3d& bounds, const DrawShapeToolParameters& parameters) const override;
};

class DrawShapeToolUvSphereExtension : public DrawShapeToolExtension
{
public:
  explicit DrawShapeToolUvSphereExtension(MapDocument& document);

  const std::string& name() const override;
  const std::filesystem::path& iconPath() const override;
  Result<std::vector<mdl::Brush>> createBrushes(
    const vm::bbox3d& bounds, const DrawShapeToolParameters& parameters) const override;
};

class DrawShapeToolStairsExtension : public DrawShapeToolExtension
{
public:
  explicit DrawShapeToolStairsExtension(MapDocument& document);

  const std::string& name() const override;
  const std::filesystem::path& iconPath() const override;
  Result<std::vector<mdl::Brush>> createBrushes(
    const vm::bbox3d& bounds, const DrawShapeToolParameters& parameters) const override;
};

class DrawShapeToolArchExtension : public DrawShapeToolExtension
{
public:
  explicit DrawShapeToolArchExtension(MapDocument& document);

  const std::string& name() const override;
  const std::filesystem::path& iconPath() const override;
  Result<std::vector<mdl::Brush>> createBrushes(
    const vm::bbox3d& bounds, const DrawShapeToolParameters& parameters) const override;
};

class DrawShapeToolRoofExtension : public DrawShapeToolExtension
{
public:
  explicit DrawShapeToolRoofExtension(MapDocument& document);

  const std::string& name() const override;
  const std::filesystem::path& iconPath() const override;
  Result<std::vector<mdl::Brush>> createBrushes(
    const vm::bbox3d& bounds, const DrawShapeToolParameters& parameters) const override;
  Result<std::vector<mdl::Brush>> createBrushesForSelection(
    const vm::bbox3d& bounds, const DrawShapeToolParameters& parameters) const override;
};

class DrawShapeToolRockExtension : public DrawShapeToolExtension
{
public:
  explicit DrawShapeToolRockExtension(MapDocument& document);

  const std::string& name() const override;
  const std::filesystem::path& iconPath() const override;
  Result<std::vector<mdl::Brush>> createBrushes(
    const vm::bbox3d& bounds, const DrawShapeToolParameters& parameters) const override;
  void brushesWereCreated(DrawShapeToolParameters& parameters) const override;
};

std::vector<std::unique_ptr<DrawShapeToolExtension>> createDrawShapeToolExtensions(
  MapDocument& document);

/**
 * Adds roofs with the parameters on top of the selected walls. If brushes that tools
 * create are grouped, every roof gets a group of its own. The roofs that it added last
 * follow the parameters for as long as they stay selected and nothing else changes, and
 * adding roofs while they are selected replaces them instead of putting roofs on them.
 */
class RoofAdder
{
private:
  MapDocument& m_document;
  DrawShapeToolParameters& m_parameters;
  std::vector<mdl::RoofPlan> m_plans;
  mdl::RoofShape m_shape;
  std::vector<mdl::Node*> m_roofs;
  NotifierConnection m_notifierConnection;

public:
  RoofAdder(MapDocument& document, DrawShapeToolParameters& parameters);

  bool addRoof();
};

} // namespace tb::ui
