#include "compositor/client/ClientWindow.hpp"
#include "compositor/client/ClientWindowControl.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/window/animation/WindowAnimation.hpp"
#include "config/desktop/DesktopPreferenceStore.hpp"
#include "config/desktop/DesktopPreferences.hpp"
#include "core/log/Log.hpp"
#include "core/log/StallTrace.hpp"

#include <cmath>
#include <krakenwx/wayland/server/protocols/BackgroundEffect.hpp>
#include <krakenwx/wayland/server/protocols/ForeignToplevel.hpp>
#include <krakenwx/wayland/server/protocols/XdgActivation.hpp>
#include <krakenwx/wayland/server/protocols/XdgDecoration.hpp>
#include <krakenwx/wayland/server/XdgShell.hpp>
#include <krakenwx/wayland/xwayland/XWayland.hpp>

#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace LunaDash {

WaylandCompositor::Impl::Impl(WaylandCompositor *owner)
    : q(owner), mainLoop(MainLoop::create()) {
  if (!mainLoop)
    throw std::runtime_error("LunaDash could not create its event loop.");
  loadOutputSizePreferences();
  usableArea = Rect(0, 0, virtualOutputSize.width(), virtualOutputSize.height());
}

WaylandCompositor::Impl::~Impl() { releaseRuntime(); }

bool WaylandCompositor::Impl::fail(const std::string &message) {
  logCritical("LunaDash: %s", message.c_str());
  q->lifecycle_.processFailure = true;
  terminateEventLoop(2);
  return false;
}

bool WaylandCompositor::Impl::initialize() {
  DisplayServer::Options serverOptions;
  serverOptions.graphics = options().graphics;
  serverOptions.platform = options().platform;
  serverOptions.outputSize = virtualOutputSize;
  serverOptions.fullscreen = options().fullscreen;
  std::string error;
  server = DisplayServer::create(*mainLoop, serverOptions, &error);
  if (!server)
    return fail(error);
  displaySettings = std::make_unique<DisplaySettings>(*server);
  fullscreenBackdrop = std::make_unique<kwx::scene::RectNode>(
      layers().fullscreen, 1, 1, kwx::render::Color{0, 0, 0, 1});
  fullscreenBackdrop->setEnabled(false);
  input = std::make_unique<InputSeat>(*server);
  if (!input->start(&error))
    return fail(error);
  clipboard = std::make_unique<ClipboardKeeper>(mainLoop->loop(), input->seat());
  layerSurfaces = LayerSurfaces::create(*server);
  lockScreen = LockScreen::create(*server, *input);
  outputCapture = OutputCapture::create(*server, input->cursor().tree());
  auto &display = server->display();
  decorations = kwx::wayland::XdgDecorationManager::create(display);
  activation = kwx::wayland::XdgActivation::create(display);
  foreign = kwx::wayland::XdgForeign::create(display);
  foreignToplevels = kwx::wayland::ForeignToplevels::create(display);
  backgroundEffects = kwx::wayland::BackgroundEffectManager::create(display);
  if (!layerSurfaces || !lockScreen || !outputCapture || !decorations ||
      !activation || !foreign || !foreignToplevels || !backgroundEffects)
    return fail("The compositor's Wayland globals could not be created.");

  connections.add(server->xdgShell().newToplevel.connect(
      [this](kwx::wayland::XdgToplevel &toplevel) {
        StallTrace::Section trace("new window");
        addXdgToplevel(toplevel);
      }));
  connections.add(server->beforePaint.connect(
      [this](DisplayServer::Output &output, kwx::anim::Time time) {
        presentOutput(output);
        beforePaint(time);
      }));
  connections.add(server->layoutChanged.connect([this] { relayoutOutputs(); }));
  connections.add(server->outputAdded.connect([this](DisplayServer::Output &) {
    updateNightLight();
    relayoutOutputs();
  }));
  connections.add(
      server->outputRemoved.connect([this](DisplayServer::Output &) {
        relayoutOutputs();
      }));
  connections.add(lockScreen->changed.connect(
      [this](bool locked) { sessionLockChanged(locked); }));
  connections.add(decorations->newDecoration.connect(
      [this](kwx::wayland::XdgDecoration &decoration) {
        watchDecoration(decoration);
      }));
  connections.add(activation->requestActivate.connect(
      [this](const kwx::wayland::XdgActivation::Request &request) {
        activate(request);
      }));
  watchLayerSurfaces();
  watchInput();
  return true;
}

bool WaylandCompositor::Impl::start() {
  std::string error;
  if (!server->start(options().socket, &error))
    return fail(error);
  logInfo("LunaDash Wayland socket: %s (%s, %s)", options().socket.c_str(),
          server->platformName().c_str(), graphicsName(server->graphics()));
  return true;
}

void WaylandCompositor::Impl::releaseRuntime() {
  if (!server)
    return;
  connections.clear();
  splash.reset();
  shellHold.reset();
  quickTileOutline.reset();
  // Windows hold scene nodes and protocol objects: they go first.
  q->clients_.clear();
  x11.reset();
  workspaceProtocol.reset();
  backgroundEffects.reset();
  foreignToplevels.reset();
  // Its globals belong to the display the server destroys.
  foreign.reset();
  activation.reset();
  decorations.reset();
  outputCapture.reset();
  lockScreen.reset();
  layerSurfaces.reset();
  clipboard.reset();
  input.reset();
  displaySettings.reset();
  fullscreenBackdrop.reset();
  server.reset();
}

int WaylandCompositor::Impl::runEventLoop(bool profile) {
  mainLoop->setProfile(profile);
  const int status = mainLoop->run();
  if (status != 0 && exitCode == 0)
    q->lifecycle_.processFailure = true;
  return status;
}

void WaylandCompositor::Impl::terminateEventLoop(int status) {
  exitCode = status;
  mainLoop->stop(status);
}

bool WaylandCompositor::Impl::scheduleCallback(int delayMilliseconds,
                                               std::function<void()> callback) {
  return mainLoop->schedule(delayMilliseconds, std::move(callback));
}

void WaylandCompositor::Impl::scheduleFrames() {
  if (server)
    server->scheduleFrames();
}

Size WaylandCompositor::Impl::outputSize() const {
  const auto *primary = server ? server->primaryOutput() : nullptr;
  const Rect area = primary ? primary->area() : Rect();
  return area.isValid() ? area.size() : virtualOutputSize;
}

Rect WaylandCompositor::Impl::layoutBox() const {
  const Rect box = server ? server->layoutBox() : Rect();
  return box.isValid() ? box
                       : Rect(0, 0, virtualOutputSize.width(),
                              virtualOutputSize.height());
}

void WaylandCompositor::Impl::loadOutputSizePreferences() {
  virtualOutputSize = LunaDash::virtualOutputSize(desktopPreferences());
  if (displaySettings)
    displaySettings->reloadPreferences();
}

void WaylandCompositor::Impl::relayoutOutputs() {
  const auto *primary = server ? server->primaryOutput() : nullptr;
  const Rect usable = primary && layerSurfaces
                          ? layerSurfaces->usableArea(*primary)
                          : Rect(0, 0, outputSize().width(),
                                 outputSize().height());
  usableArea = shellHold ? shellHold->area() : usable;
  q->arrange();
}

Json WaylandCompositor::Impl::displaySnapshot() const {
  Json snapshot = displaySettings ? displaySettings->snapshot() : Json::object();
  const auto &loop = mainLoop->stats();
  snapshot["frameCallbacks"] = static_cast<std::int64_t>(frameWork.frames);
  snapshot["frameWorkMs"] = static_cast<double>(frameWork.lastUsec) / 1000.0;
  snapshot["maxFrameWorkMs"] = static_cast<double>(frameWork.maxUsec) / 1000.0;
  snapshot["slowFrames"] = static_cast<std::int64_t>(frameWork.slow);
  snapshot["eventLoop"] = {
      {"dispatchCalls", static_cast<std::int64_t>(loop.dispatches)},
      {"lastDispatchMs", static_cast<double>(loop.lastUsec) / 1000.0},
      {"maxDispatchMs", static_cast<double>(loop.maxUsec) / 1000.0},
      {"slowDispatches", static_cast<std::int64_t>(loop.slow)}};
  return snapshot;
}

void WaylandCompositor::Impl::updateNightLight() {
  const auto preferences = desktopPreferences();
  const int temperature =
      preferences.value("eyeCare", false)
          ? preferences.value("eyeCareTemperature", 4500)
          : kNeutralTemperature;
  if (server && !server->setNightTemperature(std::clamp(
                    temperature, kNightLightMinimum, kNeutralTemperature)))
    logWarning("LunaDash cannot warm the outputs to %d K.", temperature);
}

void WaylandCompositor::Impl::presentOutput(DisplayServer::Output &output) {
  // A fullscreen window fills the primary output while nothing covers it:
  // not the lock screen, the overview, or a window it stepped aside for.
  const kwx::wayland::SurfaceState *fullscreen = nullptr;
  if (&output == server->primaryOutput() && !sessionLocked() &&
      !q->overviewShown())
    if (const ClientWindow *client = q->workspaceFullscreen();
        client && !q->steppedAsideFor(*client)) {
      const kwx::wayland::Surface *surface =
          client->toplevel ? &client->toplevel->xdgSurface().surface()
          : client->x11    ? client->x11->surface()
                           : nullptr;
      if (surface)
        fullscreen = &surface->current();
    }
  server->present(output, fullscreen);
}

void WaylandCompositor::Impl::beforePaint(kwx::anim::Time time) {
  const auto started = std::chrono::steady_clock::now();
  StallTrace::Section trace("frame");
  const auto presentNs = static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          time.time_since_epoch())
          .count());
  if (q->windowAnimations_)
    q->windowAnimations_->advance(presentNs);
  q->advanceOverview(presentNs);
  if (splash && !splash->advance(presentNs, outputSize().width(),
                                 outputSize().height()))
    splash.reset();
  if (shellHold && !shellHold->advance(presentNs)) {
    shellHold.reset();
    relayoutOutputs();
  }
  // Commits since the last frame reset zoomed windows to their own size.
  const Rect layout = layoutBox();
  for (const auto &client : q->clients_) {
    applyClientContentScale(*client);
    updateWindowBorder(client.get());
    // Menus may leave the window but not the screen.
    if (client->scene.xdg && client->state.mapped) {
      const kwx::Mat4 origin = client->scene.xdg->tree().layoutMatrix();
      client->scene.xdg->setPopupBounds(kwx::Rect(
          layout.x() - static_cast<int>(std::lround(origin(0, 3))),
          layout.y() - static_cast<int>(std::lround(origin(1, 3))),
          layout.width(), layout.height()));
    }
  }
  updateWindowEffects();
  if ((q->windowAnimations_ && q->windowAnimations_->activeCount() > 0) ||
      q->overviewShown() || splash || (shellHold && shellHold->fading()))
    scheduleFrames();

  ++frameWork.frames;
  frameWork.lastUsec = std::chrono::duration_cast<std::chrono::microseconds>(
                           std::chrono::steady_clock::now() - started)
                           .count();
  frameWork.maxUsec = std::max(frameWork.maxUsec, frameWork.lastUsec);
  if (frameWork.lastUsec >= 4000)
    ++frameWork.slow;
}

} // namespace LunaDash
