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

#include "ui/LightingPreviewWatcher.h"

#include <QFileSystemWatcher>
#include <QTimer>

#include "ui/MapDocument.h"
#include "ui/QPathUtils.h"

#include <system_error>

namespace tb::ui
{
namespace
{

/**
 * How long the compiled map must be left alone before it is loaded again. The compilers
 * write a map in more than one go, and loading one while it is being written would only
 * fail.
 */
constexpr auto ReloadDelay = 500;

std::filesystem::file_time_type writeTimeOf(const std::filesystem::path& path)
{
  auto error = std::error_code{};
  const auto writeTime = std::filesystem::last_write_time(path, error);
  return error ? std::filesystem::file_time_type{} : writeTime;
}

WriteTimes writeTimesOf(const std::filesystem::path& path)
{
  return WriteTimes{
    writeTimeOf(path),
    writeTimeOf(std::filesystem::path{path}.replace_extension(".lit")),
  };
}

} // namespace

LightingPreviewWatcher::LightingPreviewWatcher(MapDocument& document, QObject* parent)
  : QObject{parent}
  , m_document{document}
  , m_watcher{new QFileSystemWatcher{this}}
  , m_timer{new QTimer{this}}
{
  m_timer->setSingleShot(true);
  m_timer->setInterval(ReloadDelay);

  connect(m_timer, &QTimer::timeout, this, &LightingPreviewWatcher::reloadIfChanged);

  // a compiler writes its map in bursts, and replaces one which is already there rather
  // than writing over it, so the directory has as much to say as the map itself
  const auto changed = [&]() { m_timer->start(); };
  connect(m_watcher, &QFileSystemWatcher::fileChanged, this, changed);
  connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, changed);

  connectObservers();
}

void LightingPreviewWatcher::connectObservers()
{
  m_notifierConnection += m_document.lightingPreviewWasLoadedNotifier.connect(
    this, &LightingPreviewWatcher::lightingPreviewWasLoaded);
  m_notifierConnection += m_document.lightingPreviewWasUnloadedNotifier.connect(
    this, &LightingPreviewWatcher::lightingPreviewWasUnloaded);
}

void LightingPreviewWatcher::lightingPreviewWasLoaded()
{
  // the lighting which the editor bakes is replaced by the session which bakes it
  if (const auto* lightingPreview = m_document.lightingPreview(); lightingPreview->baked)
  {
    stopWatching();
  }
  else
  {
    watch(lightingPreview->path);
  }
}

void LightingPreviewWatcher::lightingPreviewWasUnloaded()
{
  // reloading a preview unloads the one it replaces, which is no reason to stop watching
  if (!m_reloading)
  {
    stopWatching();
  }
}

void LightingPreviewWatcher::watch(const std::filesystem::path& path)
{
  const auto writeTimes = writeTimesOf(path);

  stopWatching();
  m_path = path;
  m_writeTimes = writeTimes;
  m_watcher->addPaths({pathAsQString(m_path), pathAsQString(m_path.parent_path())});
}

void LightingPreviewWatcher::stopWatching()
{
  m_timer->stop();
  m_path.clear();

  if (const auto paths = m_watcher->files() + m_watcher->directories(); !paths.empty())
  {
    m_watcher->removePaths(paths);
  }
}

void LightingPreviewWatcher::reloadIfChanged()
{
  const auto writeTimes = writeTimesOf(m_path);
  if (writeTimes.map != std::filesystem::file_time_type{} && writeTimes != m_writeTimes)
  {
    // a map which cannot be read is still being written, so keep watching it
    const auto path = m_path;
    m_reloading = true;
    m_document.loadLightingPreview(path);
    m_reloading = false;
    watch(path);
  }
}

} // namespace tb::ui
