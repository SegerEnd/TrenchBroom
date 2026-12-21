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


#include "ui/ShatterTool.h"

#include "base/Logger.h"
#include "base/PreferenceManager.h"
#include "mdl/AssetManager.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushNode.h"
#include "mdl/BrushShatter.h"
#include "mdl/EditorContext.h"
#include "mdl/GameConfig.h"
#include "mdl/GameInfo.h"
#include "mdl/Map.h"
#include "mdl/Map_Groups.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/MaterialManager.h"
#include "mdl/ModelUtils.h"
#include "mdl/NodeQueries.h"
#include "mdl/TagAttribute.h"
#include "mdl/Transaction.h"
#include "mdl/WorldNode.h"
#include "prefs/Preferences.h"
#include "render/BrushRenderer.h"
#include "render/RenderService.h"
#include "ui/MapDocument.h"
#include "ui/ToolPreview.h"

#include "kd/flat_map.h"
#include "kd/ranges/to.h"
#include "kd/result.h"
#include "kd/set_temp.h"

#include "vm/bbox.h"

#include <algorithm>
#include <ranges>
#include <utility>

namespace tb::ui
{
namespace
{

/** Triggers, clip brushes, liquids etc. are transparent and don't stop falling pieces. */
bool isTransparent(const mdl::BrushNode& brushNode)
{
  const auto hasTag = [](const auto& taggable) {
    return taggable.hasAttribute(mdl::TagAttributes::Transparency);
  };
  return hasTag(brushNode) || std::ranges::all_of(brushNode.brush().faces(), hasTag);
}

// shortcut: ignores patches, add them as triangle meshes to let pieces land on terrain
std::vector<const mdl::Brush*> collectObstacles(const mdl::Map& map)
{
  const auto isObstacle = [&](const mdl::BrushNode& brushNode) {
    return !brushNode.selected() && map.editorContext().visible(brushNode)
           && !isTransparent(brushNode);
  };

  return mdl::filterBrushNodes(
           mdl::collectDescendants(std::vector{&map.worldNode()}, isObstacle))
         | std::views::transform(
           [](const auto* brushNode) { return &brushNode->brush(); })
         | kdl::ranges::to<std::vector>();
}

} // namespace

ShatterTool::ShatterTool(MapDocument& document)
  : Tool{false}
  , m_document{document}
  , m_brushRenderer{std::make_unique<render::BrushRenderer>()}
{
}

ShatterTool::~ShatterTool() = default;

const ShatterParameters& ShatterTool::parameters() const
{
  return m_parameters;
}

void ShatterTool::setParameters(const ShatterParameters& parameters)
{
  m_parameters = parameters;
  updatePieces();
}

const std::optional<vm::vec3d>& ShatterTool::impact() const
{
  return m_impact;
}

void ShatterTool::setImpact(const std::optional<vm::vec3d>& impact)
{
  m_impact = impact;
  updatePieces();
}

void ShatterTool::drop()
{
  if (m_pieces.empty())
  {
    return;
  }

  const auto& map = m_document.map();
  const auto brushes = m_pieces | std::views::transform(&Piece::brush);
  const auto bounds =
    vm::bbox3d::build(brushes | std::views::transform(&mdl::Brush::bounds));

  setFrames(mdl::dropBrushes(
    brushes | std::views::transform([](const auto& brush) { return &brush; })
      | kdl::ranges::to<std::vector>(),
    collectObstacles(map),
    map.worldBounds(),
    m_impact.value_or(bounds->center()),
    m_parameters.pushSpeed));
}

size_t ShatterTool::frameCount() const
{
  return m_frames.size();
}

void ShatterTool::setFrame(const size_t frame)
{
  m_frame = frame;
  updatePreview();
}

bool ShatterTool::cancel()
{
  if (!m_frames.empty())
  {
    setFrames({});
    return true;
  }
  if (m_impact)
  {
    setImpact(std::nullopt);
    return true;
  }
  return false;
}

void ShatterTool::commit()
{
  if (m_pieces.empty())
  {
    return;
  }

  const auto ignoreNotifications = kdl::set_temp{m_ignoreNotifications};

  auto toAdd = kdl::flat_map<mdl::Node*, std::vector<std::unique_ptr<mdl::Node>>>{};
  for (size_t i = 0; i < m_pieces.size(); ++i)
  {
    toAdd[m_pieces[i].parent].push_back(std::move(m_previewBrushes[i]));
  }
  m_pieces.clear();
  m_previewBrushes.clear();
  m_brushRenderer->clear();

  auto& map = m_document.map();
  auto transaction = mdl::Transaction{map, "Shatter Brushes"};
  const auto toRemove =
    map.selection().brushes | kdl::ranges::to<std::vector<mdl::Node*>>();
  const auto addedNodes = mdl::addNodes(map, std::move(toAdd));
  mdl::deselectAll(map);
  mdl::removeNodes(map, toRemove);
  const auto groupName = pref(Preferences::GroupBrushesCreatedByTools)
                           ? std::optional<std::string>{"Rubble"}
                           : std::nullopt;
  mdl::selectAndGroupNodes(map, addedNodes, groupName);
  transaction.commit();
}

void ShatterTool::render(
  render::RenderContext& renderContext, render::RenderBatch& renderBatch)
{
  setPreviewStyle(*m_brushRenderer);
  m_brushRenderer->render(renderContext, renderBatch);

  if (m_impact)
  {
    auto renderService = render::RenderService{renderContext, renderBatch};
    renderService.setForegroundColor(pref(Preferences::HandleColor));
    renderService.renderHandle(vm::vec3f{*m_impact});
  }
}

bool ShatterTool::doActivate()
{
  if (!m_document.map().selection().hasOnlyBrushes())
  {
    return false;
  }

  m_notifierConnection +=
    m_document.documentDidChangeNotifier.connect([&]() { reset(); });
  m_notifierConnection +=
    m_document.selectionDidChangeNotifier.connect([&](const auto&) { reset(); });
  // reloading the assets deletes the materials of the pieces
  m_notifierConnection +=
    m_document.assetsWillChangeNotifier.connect([&]() { clearPieces(); });
  m_notifierConnection +=
    m_document.assetsDidChangeNotifier.connect([&]() { updatePieces(); });

  reset();
  return true;
}

bool ShatterTool::doDeactivate()
{
  m_notifierConnection.disconnect();
  clearPieces();
  return true;
}

void ShatterTool::reset()
{
  if (!m_ignoreNotifications)
  {
    setImpact(std::nullopt);
  }
}

void ShatterTool::clearPieces()
{
  m_pieces.clear();
  setFrames({});
}

void ShatterTool::updatePieces()
{
  auto& map = m_document.map();
  auto& materialManager = map.assetManager().materialManager();
  const auto hasCurrentMaterial =
    map.currentMaterialName() != mdl::BrushFace::NoMaterialName;

  m_pieces.clear();
  for (const auto* brushNode : map.selection().brushes)
  {
    const auto& faces = brushNode->brush().faces();
    const auto& largestFace = *std::ranges::max_element(faces, {}, &mdl::BrushFace::area);
    mdl::shatterBrush(
      brushNode->brush(),
      map.worldNode().mapFormat(),
      map.worldBounds(),
      hasCurrentMaterial ? map.currentMaterialName() : largestFace.materialName(),
      hasCurrentMaterial ? map.gameInfo().gameConfig.faceAttribsConfig.defaultUvAttributes
                         : largestFace.uvAttributes(),
      m_impact,
      m_parameters.pieceCount,
      m_parameters.seed)
      | kdl::transform_error([&](const auto& e) {
          map.logger().error() << "Could not shatter brush: " << e;
          return std::vector{brushNode->brush()};
        })
      | kdl::transform([&](auto brushes) {
          for (auto& brush : brushes)
          {
            for (auto& face : brush.faces())
            {
              face.setMaterial(materialManager.material(face.materialName()));
            }
            m_pieces.push_back({brushNode->parent(), std::move(brush)});
          }
        });
  }
  setFrames({});
}

void ShatterTool::updatePreview()
{
  auto& map = m_document.map();

  m_brushRenderer->clear();
  m_previewBrushes.clear();
  for (size_t i = 0; i < m_pieces.size(); ++i)
  {
    auto brush = m_pieces[i].brush;
    if (m_frame > 0)
    {
      brush.transform(map.worldBounds(), m_frames[m_frame][i], true)
        | kdl::transform_error([&](const auto& e) {
            map.logger().error() << "Could not move piece: " << e;
            brush = m_pieces[i].brush;
          });
    }
    m_previewBrushes.push_back(std::make_unique<mdl::BrushNode>(std::move(brush)));
    m_brushRenderer->addBrush(*m_previewBrushes.back());
  }
  refreshViews();
}

void ShatterTool::setFrames(std::vector<mdl::DropFrame> frames)
{
  m_frames = std::move(frames);
  setFrame(0);
  framesDidChangeNotifier();
}

} // namespace tb::ui
