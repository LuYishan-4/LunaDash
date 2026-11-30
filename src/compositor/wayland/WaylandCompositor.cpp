#include "compositor/wayland/WaylandCompositor.hpp"
#include "core/log/StallTrace.hpp"

#include "compositor/capture/ScreenCapture.hpp"
#include "compositor/commands/CompositorCommands.hpp"
#include "compositor/input/CompositorActions.hpp"
#include "compositor/client/ClientWindow.hpp"
#include "compositor/input/KeyBindings.hpp"
#include "compositor/ipc/ControlServer.hpp"
#include "compositor/plugins/ExtensionHooks.hpp"
#include "compositor/plugins/PluginManager.hpp"
#include "compositor/session/SessionActions.hpp"
#include "compositor/session/SessionEnvironment.hpp"
#include "compositor/session/SessionServices.hpp"
#include "compositor/session/SessionTuning.hpp"
#include "compositor/session/ShellLocation.hpp"
#include "compositor/wallpaper/VideoWallpaperPlayer.hpp"
#include "compositor/wallpaper/WallpaperPalette.hpp"
#include "compositor/wallpaper/WallpaperSettings.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/wayland/wlroots/WlrootsHeaders.hpp"
#include "compositor/window/WindowSwitcher.hpp"
#include "compositor/window/WindowTemplate.hpp"
#include "compositor/window/animation/AnimationProfile.hpp"
#include "compositor/window/animation/WindowAnimation.hpp"
#include "compositor/xwayland/XWaylandSupport.hpp"
#include "config/BuildConfig.hpp"
#include "config/desktop/DesktopPreferenceStore.hpp"
#include "config/desktop/DesktopPreferences.hpp"
#include "config/desktop/PreferenceKeys.hpp"
#include "core/filesystem/FileIo.hpp"
#include "core/json/JsonAccess.hpp"
#include "core/log/Log.hpp"
#include "core/process/ExecutableLookup.hpp"

#include <glib.h>

#include <algorithm>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace LunaDash {

WaylandCompositor::WaylandCompositor(const CompositorOptions &options)
    : options_(options), d(std::make_unique<Impl>(this)) {
  registerBuiltins();
  windowTemplate_ = &defaultWindowTemplate();
  windowLayout_ = createWindowLayout(*windowTemplate_);
  createDesktopServices();
  installWindowPlacementFilter();
}

bool WaylandCompositor::start() {
  std::error_code executablePathError;
  const auto executablePath =
      std::filesystem::read_symlink("/proc/self/exe", executablePathError);
  logInfo("LunaDash version: %s (%s) executable: %s", BuildConfig::version,
          BuildConfig::commit, executablePath.string().c_str());

  controlPath_ = environmentValue("LUNADASH_CONTROL");
  if (controlPath_.empty())
    controlPath_ =
        std::string(g_get_user_runtime_dir()) + "/" + options_.socket + "-control";
  ensureLegacyDesktopSettingsImported();
  clientEnvironment_ = createClientEnvironment(
      options_.socket, controlPath_, executableDirectory(),
      loadDesktopPreferences());
  // The shell is compiled while the outputs and the portals come up.
  if (!options_.noShell) {
    session_ = loadSessionConfig();
    if (!session_.error.empty())
      logWarning("Ignoring %s: %s", session_.source.c_str(),
                 session_.error.c_str());
    if (session_.shell == SessionConfig::Shell::LunaDash)
      prepareShell();
  }

  if (!d->initialize())
    return false;
  sessionServices_ = std::make_unique<SessionServices>(d->eventLoop);
  if (WorkspaceProtocol::supported())
    d->workspaceProtocol = std::make_unique<WorkspaceProtocol>(
        d->display, [this](int index) { selectWorkspace(index); },
        [this] { selectWorkspace(workspaceCount() - 1); });
  d->idleNotify = std::make_unique<IdleNotify>(d->display, d->idleInhibit, d->seat);
  d->sessionLock = std::make_unique<SessionLock>(
      d->display, &d->scene->tree,
      SessionLock::Callbacks{
          [this](wlr_surface *surface) {
            if (surface)
              d->focusSurface(surface);
            else
              wlr_seat_keyboard_notify_clear_focus(d->seat);
          },
          [this](bool locked) { d->sessionLockChanged(locked); }});
  d->updateSessionLockOutputs();

  pluginManager_->setChangedCallback([this] {
    if (!d->scheduleCallback(0, [this] { arrange(); }))
      logWarning("Could not schedule a plugin change relayout.");
  });
  windowAnimations_ = std::make_unique<SceneWindowAnimationTemplate>();
  windowAnimations_->animation().setSnapshotLayer(d->animationLayer);
  windowAnimations_->animation().setResizeHook(
      [this](wlr_scene_tree *tree, const SceneAnimationRectangle *current) {
        for (const auto &client : clients_)
          if (client->scene.tree == tree) {
            client->effects.animatedSize =
                current ? Size(current->width, current->height) : Size();
            return;
          }
      });
  windowAnimations_->configure(sceneAnimationOptions(
      windowAnimationProfile(*pluginManager_, desktopPreferences(), *windowTemplate_),
      windowTemplate_->motion));

  if (!startControlServer())
    return false;
  watchEvents();

  publishClientEnvironment(clientEnvironment_);

  startXWayland();

  publishSessionActivationEnvironment();

  logInfo("LunaDash compositor backend: wlroots socket: %s input: "
          "libinput/xkbcommon",
          options_.socket.c_str());
  return true;
}

void WaylandCompositor::registerBuiltins() {
  CompositorCommands::registerBuiltins(commands_);
  CompositorActions::registerBuiltins(actions_);
  registerBuiltinSessionHelpers(sessionHelpers_);
}

void WaylandCompositor::createDesktopServices() {
  windowSwitcher_ = std::make_unique<WindowSwitcher>(d->eventLoop);
  videoWallpaper_ = std::make_unique<VideoWallpaperPlayer>(d->eventLoop);
  screenCapture_ = std::make_unique<ScreenCapture>(d->eventLoop);
  screenCapture_->setCompletion(
      [this](const std::string &path, const std::string &error) {
        onScreenCaptureFinished(path, error);
      });
  d->scheduleCallback(0, [this] {
    const auto path = wallpaperImagePath();
    if (!path.empty())
      refreshWallpaperPalette(d->eventLoop, path, wallpaperIsVideo(path));
  });
  sessionActions_ = std::make_unique<SessionActions>();
  // Bindings name actions with their arguments; only registered ones bind.
  keyBindings_ = std::make_unique<KeyBindings>(
      [this](std::string_view action, std::string *error) {
        const auto call = parseActionCall(action, error);
        return call && checkActionCall(actions_, *call, error);
      });
  pluginManager_ = std::make_unique<PluginManager>(d->eventLoop);
  pluginManager_->loadEnabled();
}

bool WaylandCompositor::startControlServer() {
  windowSwitcher_->setChannelPath(controlPath_ + "-interaction.json");
  try {
    controlServer_ = std::make_unique<ControlServer>(
        d->eventLoop, controlPath_,
        [this](std::string_view request) {
          const auto document = parseJsonObject(request);
          const auto method = jsonString(document, "method");
          StallTrace::Section trace("command", method);
          const auto response =
              document.is_object() ? control(document) : *invalidCommand();
          // A command may have changed what subscribers follow.
          if (!method.starts_with("get-") && method != "debug")
            scheduleEvents();
          return jsonCompact(response);
        },
        [this](std::string_view request) { return subscribe(request); });
  } catch (const std::exception &error) {
    logCritical("LunaDash control socket %s: %s", controlPath_.c_str(),
                error.what());
    lifecycle_.processFailure = true;
    return false;
  }
  return true;
}

void WaylandCompositor::startXWayland() {
  xwayland_ = std::make_unique<XWaylandSupport>();
  if (environmentInt("LUDASH_DISABLE_XWAYLAND") == 1)
    return;
  auto environment = clientEnvironment_;
  environment["XCURSOR_SIZE"] = std::to_string(
      preferenceValue(desktopPreferences(), Preference::cursorSize));
  if (!xwayland_->start(d->display, d->compositor, d->seat, d->cursorManager,
                        environment,
                        [this](wlr_xwayland_surface *surface) {
                          if (d)
                            d->addXWaylandSurface(surface);
                        }))
    logWarning(
        "XWayland/XWM could not be prepared; X11 clients are unavailable.");
}

WaylandCompositor::~WaylandCompositor() {
  lifecycle_.shuttingDown = true;
  // The handles belong to the manager, which goes with the display.
  if (d)
    d->foreignToplevels.reset();
  cancelWallpaperPalette();
  videoWallpaper_->stop();
  sessionServices_.reset();
  screenCapture_.reset();
  dropStandbyShell();
  if (windowAnimations_)
    windowAnimations_->clear();
  if (xwayland_) {
    xwayland_->stop();
    xwayland_.reset();
  }
  const auto childProcesses = processes_;
  processes_.clear();
  for (const auto &process : childProcesses) {
    if (!process)
      continue;
    process->cancel();
  }
  keyBindings_.reset();
  // Everything below owns sources on the compositor event loop. Release the
  // wlroots runtime first, then remove those sources while the loop is still
  // alive; destroying the display frees the loop.
  if (d)
    d->releaseRuntime();
  controlServer_.reset();
  pluginManager_.reset();
  windowSwitcher_.reset();
  thumbnailWrite_.reset();
  d.reset();
}

ProcessRunner *WaylandCompositor::spawn(
    const std::vector<std::string> &arguments, const std::string &program,
    std::function<void(const ProcessResult &)> completion) {
  auto environment = clientEnvironment_;
  applyXWaylandEnvironment(environment, xwayland_.get());
  return launch(program, arguments, environment, std::move(completion));
}

ProcessRunner *WaylandCompositor::launch(
    const std::string &program, const std::vector<std::string> &arguments,
    const ProcessEnvironment &environment,
    std::function<void(const ProcessResult &)> completion, int input) {
  auto process = std::make_shared<ProcessRunner>(d->eventLoop, false, true);
  auto *raw = process.get();
  processes_.push_back(process);
  const std::weak_ptr<ProcessRunner> weakProcess = process;
  const bool started = process->runDetailed(
      program, arguments,
      [this, raw, weakProcess,
       completion = std::move(completion)](const ProcessResult &result) {
        if (!lifecycle_.shuttingDown && !result.success)
          logWarning("LunaDash child process exited unsuccessfully.");
        if (completion)
          completion(result);
        const auto weakOwner = weakProcess;
        if (d)
          d->scheduleCallback(0, [this, raw, weakOwner] {
            const auto locked = weakOwner.lock();
            if (locked && !locked->busy())
              std::erase(processes_, locked);
            else if (!locked)
              std::erase_if(processes_, [raw](const auto &entry) {
                return entry.get() == raw;
              });
          });
      },
      0, environment, input);
  if (started)
    return raw;
  std::erase(processes_, process);
  return nullptr;
}

void WaylandCompositor::saveState(const std::string &path) {
  std::ofstream file(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
  if (!file)
    return;
  Json xwaylandUtilities = Json::array();
  auto snapshot = describeWorkspaces();
  snapshot["clients"] = describeClients(xwaylandUtilities);
  const auto bytes = jsonIndented(snapshot);
  file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

bool WaylandCompositor::hasProcessFailure() const {
  return lifecycle_.processFailure;
}

int WaylandCompositor::runEventLoop(bool profile) {
  return d ? d->runEventLoop(profile) : 2;
}

void WaylandCompositor::terminateEventLoop(int exitCode) {
  if (d)
    d->terminateEventLoop(exitCode);
}

bool WaylandCompositor::scheduleEventLoopCallback(
    int delayMilliseconds, std::function<void()> callback) {
  return d && d->scheduleCallback(delayMilliseconds, std::move(callback));
}

} // namespace LunaDash
