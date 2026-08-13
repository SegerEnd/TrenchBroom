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

#include <QObject>

#include "base/NotifierConnection.h"

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class QProcess;
class QTemporaryDir;
class QTimer;

namespace tb::mdl
{
class Map;
class Node;
} // namespace tb::mdl

namespace tb::ui
{
class MapDocument;

/**
 * The tools that bake a lighting preview, and the arguments to run them with.
 */
struct LightingPreviewTools
{
  std::filesystem::path workDir;
  std::filesystem::path bspTool;
  std::vector<std::string> bspArguments;
  std::filesystem::path lightTool;
  std::vector<std::string> lightArguments;
};

/**
 * Derives the tools for baking a lighting preview from the compilation profiles of the
 * game of the given map. The arguments of the profile are reused so that the preview
 * matches the compiled map as closely as possible, but the arguments which cost the most
 * time are removed, since a preview does not need them.
 *
 * Returns nothing if no compilation profile runs both a BSP and a light compiler.
 */
std::optional<LightingPreviewTools> deriveLightingPreviewTools(const mdl::Map& map);

/**
 * Bakes the lighting of the map while it is being edited.
 *
 * Whenever the map changes, the session waits until the map has been quiet for a moment,
 * exports it to a temporary directory, runs the BSP and light compilers on it, and shows
 * the baked lighting in the 3D view. The map of the editor is never compiled in place, so
 * the compiled map of the game is left alone.
 */
class LightingPreviewSession : public QObject
{
  Q_OBJECT
private:
  MapDocument& m_document;

  QTimer* m_timer = nullptr;
  QProcess* m_process = nullptr;
  std::unique_ptr<QTemporaryDir> m_tempDir;
  std::function<void()> m_processSucceeded;

  bool m_enabled = false;
  bool m_bakePending = false;
  std::chrono::steady_clock::time_point m_bakeStarted;
  std::string m_lastError;

  NotifierConnection m_notifierConnection;

public:
  explicit LightingPreviewSession(MapDocument& document, QObject* parent = nullptr);
  ~LightingPreviewSession() override;

  bool enabled() const;
  void setEnabled(bool enabled);

  /** Bakes the lighting now, without waiting for the map to become quiet. */
  void bakeNow();

private:
  void connectObservers();
  void mapDidChange(const std::vector<mdl::Node*>& nodes);
  void preferenceDidChange(const std::filesystem::path& path);
  void scheduleBake();
  void startBake();
  void runTool(
    const std::filesystem::path& tool,
    const std::vector<std::string>& arguments,
    const std::filesystem::path& workDir,
    std::function<void()> onSuccess);
  void processFinished(int exitCode);
  void cancelBake();
  void showBakedLighting(const std::filesystem::path& bspPath);
  void reportError(const std::string& message);
};

} // namespace tb::ui
