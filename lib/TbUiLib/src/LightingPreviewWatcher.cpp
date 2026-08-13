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

bool fileExists(const std::filesystem::path& path)
{
  auto error = std::error_code{};
  return std::filesystem::exists(path, error) && !error;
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
  if (m_document.lightingPreviewSource() == LightingPreviewSource::File)
  {
    watch(m_document.lightingPreviewPath());
  }
  else
  {
    // the lighting which the editor bakes is replaced by the session which bakes it
    stopWatching();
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
  if (path != m_path)
  {
    stopWatching();
    m_path = path;
  }

  m_writeTimes = writeTimesOf(m_path);

  if (const auto pathString = pathAsQString(m_path);
      !m_watcher->files().contains(pathString))
  {
    m_watcher->addPath(pathString);
  }

  if (const auto directoryString = pathAsQString(m_path.parent_path());
      !directoryString.isEmpty() && !m_watcher->directories().contains(directoryString))
  {
    m_watcher->addPath(directoryString);
  }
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
  if (m_path.empty() || !fileExists(m_path))
  {
    return;
  }

  if (const auto writeTimes = writeTimesOf(m_path); writeTimes != m_writeTimes)
  {
    m_reloading = true;
    m_document.loadLightingPreview(m_path);
    m_reloading = false;

    // a map which was replaced rather than written over is no longer being watched, and
    // one which could not be read is watched until it can be
    watch(m_path);
  }
}

} // namespace tb::ui
