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

#include <filesystem>

class QFileSystemWatcher;
class QTimer;

namespace tb::ui
{
class MapDocument;

/** When the compiled map of a lighting preview and its colored lighting were written. */
struct WriteTimes
{
  std::filesystem::file_time_type map;
  std::filesystem::file_time_type lighting;

  friend bool operator==(const WriteTimes& lhs, const WriteTimes& rhs) = default;
};

/**
 * Keeps the lighting preview of a document up to date with the compiled map it was
 * loaded from, so that compiling the map again shows the lighting which was just baked
 * without loading it again by hand.
 *
 * The lighting which the editor bakes for itself is not watched: it is replaced by the
 * session which bakes it.
 */
class LightingPreviewWatcher : public QObject
{
  Q_OBJECT
private:
  MapDocument& m_document;

  QFileSystemWatcher* m_watcher = nullptr;
  QTimer* m_timer = nullptr;

  std::filesystem::path m_path;
  WriteTimes m_writeTimes;
  /** Set while the preview is being reloaded, whose steps look like a change. */
  bool m_reloading = false;

  NotifierConnection m_notifierConnection;

public:
  explicit LightingPreviewWatcher(MapDocument& document, QObject* parent = nullptr);

private:
  void connectObservers();
  void lightingPreviewWasLoaded();
  void lightingPreviewWasUnloaded();
  void watch(const std::filesystem::path& path);
  void stopWatching();
  void reloadIfChanged();
};

} // namespace tb::ui
