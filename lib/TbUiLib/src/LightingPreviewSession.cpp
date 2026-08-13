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

#include "ui/LightingPreviewSession.h"

#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>

#include "base/Logger.h"
#include "base/PreferenceManager.h"
#include "el/Interpolate.h"
#include "el/VariableStore.h"
#include "mdl/CompilationConfig.h"
#include "mdl/CompilationProfile.h"
#include "mdl/CompilationTask.h"
#include "mdl/ExportOptions.h"
#include "mdl/GameInfo.h"
#include "mdl/LightmapPreview.h"
#include "mdl/Map.h"
#include "prefs/Preferences.h"
#include "ui/CompilationVariables.h"
#include "ui/MapDocument.h"
#include "ui/QPathUtils.h"

#include "kd/cmd_utils.h"
#include "kd/contracts.h"
#include "kd/overload.h"
#include "kd/path_utils.h"
#include "kd/result.h"
#include "kd/string_format.h"
#include "kd/string_utils.h"

#include <algorithm>
#include <utility>

namespace tb::ui
{
namespace
{

/**
 * Flags which account for most of the running time of a full compilation, but which a
 * preview does not need: supersampling, and the light grid which the engine uses to light
 * models at runtime.
 */
const auto SkippedLightFlags =
  std::vector<std::string>{"-extra", "-extra4", "-lightgrid"};

/** Skipped flags which are followed by a value. */
const auto SkippedLightFlagsWithValue =
  std::vector<std::string>{"-lightgrid_format", "-lightgrid_dist"};

bool isTool(const std::filesystem::path& toolPath, const std::string& name)
{
  return kdl::str_to_lower(toolPath.stem().string()) == name;
}

std::optional<std::string> interpolate(
  const el::VariableStore& variables, const std::string& spec)
{
  try
  {
    auto result = std::optional<std::string>{};
    el::interpolate(variables, spec)
      | kdl::transform([&](auto value) { result = std::move(value); })
      | kdl::transform_error([](auto) {});
    return result;
  }
  catch (const std::exception&)
  {
    return std::nullopt;
  }
}

bool isMapOrBspPath(const std::string& argument)
{
  const auto lower = kdl::str_to_lower(argument);
  return lower.ends_with(".map") || lower.ends_with(".bsp");
}

std::vector<std::string> previewBspArguments(
  const std::vector<std::string>& arguments,
  const std::filesystem::path& mapPath,
  const std::filesystem::path& bspPath)
{
  auto result = std::vector<std::string>{};
  for (const auto& argument : arguments)
  {
    // the paths of the profile are replaced by the paths of the preview
    if (!isMapOrBspPath(argument))
    {
      result.push_back(argument);
    }
  }

  result.push_back(mapPath.string());
  result.push_back(bspPath.string());
  return result;
}

std::vector<std::string> previewLightArguments(
  const std::vector<std::string>& arguments, const std::filesystem::path& bspPath)
{
  auto result = std::vector<std::string>{};
  for (size_t i = 0; i < arguments.size(); ++i)
  {
    const auto argument = kdl::str_to_lower(arguments[i]);
    if (
      std::ranges::find(SkippedLightFlagsWithValue, argument)
      != SkippedLightFlagsWithValue.end())
    {
      ++i;
    }
    else if (
      !isMapOrBspPath(argument)
      && std::ranges::find(SkippedLightFlags, argument) == SkippedLightFlags.end())
    {
      result.push_back(arguments[i]);
    }
  }

  result.push_back(bspPath.string());
  return result;
}

} // namespace

std::optional<LightingPreviewTools> deriveLightingPreviewTools(const mdl::Map& map)
{
  for (const auto& profile : map.gameInfo().compilationConfig.profiles)
  {
    const auto workDir =
      interpolate(CompilationWorkDirVariables{map}, profile.workDirSpec).value_or("");
    const auto variables = CompilationVariables{map, workDir};

    auto tools = LightingPreviewTools{};
    tools.workDir = kdl::parse_path(workDir);

    for (const auto& task : profile.tasks)
    {
      std::visit(
        kdl::overload(
          [&](const mdl::CompilationRunTool& runTool) {
            if (!runTool.enabled)
            {
              return;
            }

            const auto tool = interpolate(variables, runTool.toolSpec);
            const auto parameters = interpolate(variables, runTool.parameterSpec);
            if (!tool || !parameters)
            {
              return;
            }

            const auto toolPath = kdl::parse_path(*tool);
            if (isTool(toolPath, "qbsp") && tools.bspTool.empty())
            {
              tools.bspTool = toolPath;
              tools.bspArguments = kdl::cmd_parse_args(*parameters);
            }
            else if (isTool(toolPath, "light") && tools.lightTool.empty())
            {
              tools.lightTool = toolPath;
              tools.lightArguments = kdl::cmd_parse_args(*parameters);
            }
          },
          [](const auto&) {}),
        task);
    }

    if (!tools.bspTool.empty() && !tools.lightTool.empty())
    {
      return tools;
    }
  }

  return std::nullopt;
}

LightingPreviewSession::LightingPreviewSession(MapDocument& document, QObject* parent)
  : QObject{parent}
  , m_document{document}
  , m_timer{new QTimer{this}}
{
  m_timer->setSingleShot(true);
  connect(m_timer, &QTimer::timeout, this, [&]() { startBake(); });

  connectObservers();

  setEnabled(pref(Preferences::AutoBakeLighting));
}

LightingPreviewSession::~LightingPreviewSession()
{
  cancelBake();
}

bool LightingPreviewSession::enabled() const
{
  return m_enabled;
}

void LightingPreviewSession::setEnabled(const bool enabled)
{
  if (enabled == m_enabled)
  {
    return;
  }

  m_enabled = enabled;

  if (m_enabled)
  {
    bakeNow();
  }
  else
  {
    m_timer->stop();
    cancelBake();

    if (m_document.isLightingPreviewLoaded())
    {
      m_document.unloadLightingPreview();
    }
  }
}

void LightingPreviewSession::bakeNow()
{
  m_timer->stop();
  startBake();
}

void LightingPreviewSession::connectObservers()
{
  m_notifierConnection += m_document.nodesWereAddedNotifier.connect(
    this, &LightingPreviewSession::mapDidChange);
  m_notifierConnection += m_document.nodesWereRemovedNotifier.connect(
    this, &LightingPreviewSession::mapDidChange);
  m_notifierConnection += m_document.nodesDidChangeNotifier.connect(
    this, &LightingPreviewSession::mapDidChange);

  auto& prefs = PreferenceManager::instance();
  m_notifierConnection += prefs.preferenceDidChangeNotifier.connect(
    this, &LightingPreviewSession::preferenceDidChange);
}

void LightingPreviewSession::preferenceDidChange(const std::filesystem::path&)
{
  setEnabled(pref(Preferences::AutoBakeLighting));
}

void LightingPreviewSession::mapDidChange(const std::vector<mdl::Node*>&)
{
  if (m_enabled)
  {
    // the baked lighting now shows geometry which has moved or is gone, and another bake
    // is about to replace it
    m_document.setLightingPreviewStale();
  }
  scheduleBake();
}

void LightingPreviewSession::scheduleBake()
{
  if (m_enabled)
  {
    // whatever is baking now is baking a map that no longer exists, and it takes cpu away
    // from the editor while it finishes
    cancelBake();
    m_timer->start(pref(Preferences::LightingPreviewDelay));
  }
}

void LightingPreviewSession::startBake()
{
  if (!m_enabled)
  {
    return;
  }

  if (m_process)
  {
    // let the running bake finish, then bake again with the current state of the map
    m_bakePending = true;
    return;
  }

  m_bakePending = false;
  m_bakeStarted = std::chrono::steady_clock::now();

  const auto tools = deriveLightingPreviewTools(m_document.map());
  if (!tools)
  {
    reportError(
      "Couldn't find a BSP and a light compiler in the compilation profiles of this "
      "game");
    m_enabled = false;
    return;
  }

  if (!m_tempDir)
  {
    m_tempDir = std::make_unique<QTemporaryDir>();
  }

  if (!m_tempDir->isValid())
  {
    reportError("Couldn't create a temporary directory for the lighting preview");
    m_enabled = false;
    return;
  }

  const auto tempPath = pathFromQString(m_tempDir->path());
  const auto mapPath = tempPath / "preview.map";
  const auto bspPath = tempPath / "preview.bsp";

  auto exported = false;
  m_document.map().exportAs(
    mdl::MapExportOptions{mapPath, true, std::nullopt, std::nullopt})
    | kdl::transform([&]() { exported = true; }) | kdl::transform_error([&](auto e) {
        reportError("Couldn't export the map: " + e.msg);
      });

  if (!exported)
  {
    return;
  }

  runTool(
    tools->bspTool,
    previewBspArguments(tools->bspArguments, mapPath, bspPath),
    tools->workDir,
    [this, tools = *tools, bspPath]() {
      runTool(
        tools.lightTool,
        previewLightArguments(tools.lightArguments, bspPath),
        tools.workDir,
        [this, bspPath]() { showBakedLighting(bspPath); });
    });
}

void LightingPreviewSession::runTool(
  const std::filesystem::path& tool,
  const std::vector<std::string>& arguments,
  const std::filesystem::path& workDir,
  std::function<void()> onSuccess)
{
  contract_pre(m_process == nullptr);

  auto argumentList = QStringList{};
  for (const auto& argument : arguments)
  {
    argumentList << QString::fromStdString(argument);
  }

  m_processSucceeded = std::move(onSuccess);
  m_process = new QProcess{this};

  connect(
    m_process,
    QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
    this,
    [&](const int exitCode, const QProcess::ExitStatus) { processFinished(exitCode); });
  connect(m_process, &QProcess::errorOccurred, this, [&](const QProcess::ProcessError) {
    processFinished(-1);
  });

  m_process->setProcessEnvironment(QProcessEnvironment::systemEnvironment());
  m_process->setWorkingDirectory(pathAsQString(workDir));
  m_process->setProgram(pathAsQString(tool));
  m_process->setArguments(argumentList);
  m_process->start();
}

void LightingPreviewSession::processFinished(const int exitCode)
{
  auto* process = std::exchange(m_process, nullptr);
  auto onSuccess = std::exchange(m_processSucceeded, {});

  if (!process)
  {
    return;
  }

  const auto output = QString::fromLocal8Bit(process->readAllStandardOutput())
                      + QString::fromLocal8Bit(process->readAllStandardError());
  const auto program = process->program();

  process->disconnect(this);
  process->deleteLater();

  if (exitCode == 0)
  {
    if (onSuccess)
    {
      onSuccess();
    }
  }
  else
  {
    reportError(
      pathFromQString(program).filename().string()
      + " failed: " + output.trimmed().right(500).toStdString());
  }

  if (m_bakePending)
  {
    startBake();
  }
}

void LightingPreviewSession::cancelBake()
{
  m_bakePending = false;
  m_processSucceeded = {};

  if (auto* process = std::exchange(m_process, nullptr))
  {
    process->disconnect(this);
    process->kill();
    process->deleteLater();
  }
}

void LightingPreviewSession::showBakedLighting(const std::filesystem::path& bspPath)
{
  mdl::loadLightmapPreview(bspPath) | kdl::transform([&](auto preview) {
    m_lastError.clear();
    m_document.setLightingPreview(std::move(preview), bspPath);

    // a bake which takes this long is worth knowing about, since it is how long the
    // lighting of a change lags behind it
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - m_bakeStarted);
    if (elapsed > std::chrono::seconds{1})
    {
      m_document.logger().info()
        << "Baked the lighting preview in " << elapsed.count() << " ms";
    }
  }) | kdl::transform_error([&](auto e) { reportError(e.msg); });
}

void LightingPreviewSession::reportError(const std::string& message)
{
  // the same error would otherwise be logged after every change to the map
  if (message != m_lastError)
  {
    m_lastError = message;
    m_document.logger().error() << "Lighting preview: " << message;
  }
}

} // namespace tb::ui
