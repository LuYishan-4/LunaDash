#include "compositor/session/SessionTuning.hpp"
#include "compositor/session/ShellHold.hpp"
#include "compositor/session/ShellLocation.hpp"
#include "compositor/session/ShellRendering.hpp"
#include "compositor/wallpaper/WallpaperSettings.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/wayland/WaylandCompositor.hpp"
#include "compositor/xwayland/XWaylandSupport.hpp"
#include "config/appearance/AppearancePalette.hpp"
#include "config/desktop/DesktopPreferences.hpp"
#include "core/log/Log.hpp"
#include "core/text/Url.hpp"

#include <algorithm>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>

namespace LunaDash {

bool WaylandCompositor::sessionShellCommand(std::string *program,
                                            std::vector<std::string> *arguments,
                                            ProcessEnvironment *environment) {
  const auto shell = locateSessionShell();
  if (shell.empty()) {
    logWarning("The LunaDash shell (shell.slint) was not found in any search location.");
    return false;
  }
  *program = findSlintLu();
  if (program->empty()) {
    logWarning("SlintLu is unavailable; install it to run the LunaDash shell.");
    return false;
  }
  const auto wallpaperPath = wallpaperImagePath();
  (*environment)["LUNADASH_WALLPAPER"] =
      wallpaperPath.empty() ? std::string{} : localFileUri(wallpaperPath);
  // Its first frame has the right colors without waiting for the portal.
  (*environment)["SLINTLU_COLOR_SCHEME"] =
      appearanceIsDark(desktopPreferences()) ? "dark" : "light";
  ShellRenderingEnvironment rendering;
  for (const auto *key : {"LUDASH_SHELL_RENDERER", "SLINTLU_RENDERER"})
    if (const auto value = environment->find(key); value != environment->end())
      rendering.emplace(key, value->second);
  if (!configureSlintLuRendering(rendering)) {
    logWarning(
        "LUDASH_SHELL_RENDERER must be auto, opengl, vulkan, or software.");
    lifecycle_.processFailure = true;
    return false;
  }
  for (const auto &[key, value] : rendering)
    (*environment)[key] = value;
  *arguments = {"--config", shell};
  // An installed shell only changes with an upgrade, file by file: reloading
  // it then would freeze the desktop and could mix two versions.
  if (::access((shell + "/shell.slint").c_str(), W_OK) != 0)
    arguments->push_back("--no-reload");
  return true;
}

void WaylandCompositor::prepareShell() {
  if (standbyShell_.process)
    return;
  std::string program;
  std::vector<std::string> arguments;
  auto environment = clientEnvironment_;
  if (!sessionShellCommand(&program, &arguments, &environment))
    return;
  // There is no display of ours yet; another one is not the shell's.
  for (const auto *name : {"WAYLAND_DISPLAY", "WAYLAND_SOCKET", "DISPLAY", "XAUTHORITY"})
    environment.erase(name);
  arguments.push_back("--standby");
  int input[2] = {-1, -1};
  if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, input) != 0)
    return;
  const auto started = std::make_shared<bool>(false);
  auto *process = launch(program, arguments, environment,
                         [this, started](const ProcessResult &) {
                           if (*started) {
                             sessionShellExited();
                             return;
                           }
                           // Such as a SlintLu that cannot stand by: startShell()
                           // runs it as usual.
                           if (standbyShell_.started == started)
                             dropStandbyShell();
                         },
                         input[1]);
  ::close(input[1]);
  if (!process) {
    ::close(input[0]);
    return;
  }
  standbyShell_ = {process, input[0], started, std::move(environment)};
}

void WaylandCompositor::dropStandbyShell() {
  if (standbyShell_.input >= 0)
    ::close(standbyShell_.input);
  standbyShell_ = {};
}

bool WaylandCompositor::startStandbyShell(const ProcessEnvironment &environment) {
  if (!standbyShell_.process)
    return false;
  // SlintLu's --standby: what changed since it was started, then an empty
  // entry. The end of its input alone makes it exit.
  std::string changes;
  for (const auto &[name, value] : environment)
    if (const auto before = standbyShell_.environment.find(name);
        before == standbyShell_.environment.end() || before->second != value)
      changes += name + "=" + value + '\0';
  for (const auto &[name, value] : standbyShell_.environment)
    if (!environment.contains(name))
      changes += name + '\0';
  changes += '\0';
  const auto sent = ::send(standbyShell_.input, changes.data(), changes.size(),
                           MSG_NOSIGNAL | MSG_DONTWAIT);
  const bool complete = sent == static_cast<ssize_t>(changes.size());
  *standbyShell_.started = complete;
  if (complete)
    sessionShellStarted(standbyShell_.process);
  dropStandbyShell();
  return complete;
}

void WaylandCompositor::startShell() {
  std::string program;
  std::vector<std::string> arguments;
  auto environment = clientEnvironment_;
  applyXWaylandEnvironment(environment, xwayland_.get());
  if (!sessionShellCommand(&program, &arguments, &environment)) {
    dropStandbyShell();
    return;
  }
  logInfo("LunaDash shell: %s", arguments[1].c_str());
  if (startStandbyShell(environment))
    return;
  if (auto *process =
          launch(program, arguments, environment,
                 [this](const ProcessResult &) { sessionShellExited(); }))
    sessionShellStarted(process);
}

void WaylandCompositor::sessionShellStarted(ProcessRunner *process) {
  const auto found = std::ranges::find(processes_, process,
                                       [](const auto &entry) { return entry.get(); });
  if (found == processes_.end())
    return;
  d->shellProcess = process->processId();
  d->scheduleCallback(
      SessionTuning::shellHealthyAfterMs,
      [this, shell = std::weak_ptr<ProcessRunner>(*found)] {
        if (const auto active = shell.lock(); active && active->busy())
          lifecycle_.shellRestartFailures = 0;
      });
}

void WaylandCompositor::sessionShellExited() {
  if (lifecycle_.shuttingDown || lifecycle_.testStopping ||
      lifecycle_.logoutPending || lifecycle_.shellRestartScheduled)
    return;

  const int exponent = std::min(lifecycle_.shellRestartFailures,
                                SessionTuning::shellRestartMaxExponent);
  const int delayMs = std::min(SessionTuning::shellRestartMaxMs,
                               SessionTuning::shellRestartBaseMs * (1 << exponent));
  ++lifecycle_.shellRestartFailures;
  lifecycle_.shellRestartScheduled = true;
  logWarning("LunaDash shell exited; restarting it in %d ms", delayMs);

  prepareShell();
  d->scheduleCallback(delayMs, [this] {
    lifecycle_.shellRestartScheduled = false;
    if (lifecycle_.shuttingDown || lifecycle_.testStopping ||
        lifecycle_.logoutPending)
      return;
    startShell();
  });
}

void WaylandCompositor::Impl::watchShellClient(wlr_layer_surface_v1 *surface) {
  auto *client = wl_resource_get_client(surface->resource);
  pid_t process = -1;
  wl_client_get_credentials(client, &process, nullptr, nullptr);
  if (shellClient || process != shellProcess)
    return;
  struct Watch {
    wl_listener destroy;
    Impl *impl;
  };
  auto *watch = new Watch{{}, this};
  // Runs before the client's surfaces go.
  watch->destroy.notify = [](wl_listener *listener, void *) {
    auto *ended = wl_container_of(listener, static_cast<Watch *>(nullptr), destroy);
    ended->impl->holdShell();
    ended->impl->shellClient = nullptr;
    delete ended;
  };
  wl_client_add_destroy_listener(client, &watch->destroy);
  shellClient = client;
}

void WaylandCompositor::Impl::holdShell() {
  const auto &lifecycle = q->lifecycle_;
  if (lifecycle.shuttingDown || lifecycle.testStopping || lifecycle.logoutPending)
    return;
  auto hold = std::make_shared<ShellHold>(usableArea);
  for (auto *layer : layers) {
    if (!layer->mapped || !layer->surface || !layer->sceneLayer ||
        wl_resource_get_client(layer->surface->resource) != shellClient ||
        layer->surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY ||
        layer->surface->current.keyboard_interactive !=
            ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE)
      continue;
    auto *tree = layer->sceneLayer->tree;
    hold->keep(tree->node.parent, tree);
    layer->held = true;
  }
  if (hold->empty())
    return;
  shellHold = std::move(hold);
  scheduleCallback(SessionTuning::shellHoldTimeoutMs,
                   [this, held = std::weak_ptr<ShellHold>(shellHold)] {
                     if (shellHold && held.lock() == shellHold)
                       finishShellHold(0);
                   });
}

void WaylandCompositor::Impl::finishShellHold(int delayMs) {
  if (!shellHold || shellHold->fading())
    return;
  scheduleCallback(delayMs, [this, held = std::weak_ptr<ShellHold>(shellHold)] {
    if (!shellHold || held.lock() != shellHold)
      return;
    shellHold->finish();
    for (const auto *state : outputs)
      if (state && state->output)
        wlr_output_schedule_frame(state->output);
  });
}

void WaylandCompositor::Impl::advanceShellHold(std::uint64_t nowNs) {
  if (!shellHold)
    return;
  if (!shellHold->advance(nowNs)) {
    shellHold.reset();
    arrangeLayers();
    q->arrange();
    return;
  }
  if (shellHold->fading())
    for (const auto *state : outputs)
      if (state && state->output)
        wlr_output_schedule_frame(state->output);
}

} // namespace LunaDash
