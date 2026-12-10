// Diagnostics for `lunadashctl debug`: compositor state that `status` does not report,
// such as input focus, the cursor image, layer surfaces, helper processes and frame timing.
#include "compositor/wayland/Register.hpp"

#include "compositor/capture/ScreenCapture.hpp"
#include "compositor/client/ClientWindow.hpp"
#include "compositor/display/DesktopScene.hpp"
#include "compositor/window/animation/WindowAnimation.hpp"
#include "config/BuildConfig.hpp"
#include "core/filesystem/FileIo.hpp"

#include <filesystem>

namespace LunaDash {
namespace {

using kwx::wayland::LayerState;

const char *layerName(LayerState::Layer layer) {
  switch (layer) {
  case LayerState::Layer::Background:
    return "background";
  case LayerState::Layer::Bottom:
    return "bottom";
  case LayerState::Layer::Top:
    return "top";
  case LayerState::Layer::Overlay:
    return "overlay";
  }
  return "unknown";
}

const char *keyboardInteractivity(LayerState::Keyboard mode) {
  switch (mode) {
  case LayerState::Keyboard::None:
    return "none";
  case LayerState::Keyboard::Exclusive:
    return "exclusive";
  case LayerState::Keyboard::OnDemand:
    break;
  }
  return "on-demand";
}

} // namespace

Json WaylandCompositor::debugSnapshot() const {
  if (!d || !d->server || !d->input)
    return {{"error", "The compositor runtime is not running."}};

  // Who owns a surface: a window, a layer surface (shell) or something else.
  const auto describe = [this](kwx::wayland::Surface *surface) -> Json {
    if (!surface)
      return nullptr;
    auto *root = surface;
    while (root->subsurface())
      root = root->subsurface()->parent();
    if (auto *client = d->clientForSurface(root))
      return {{"kind", "window"}, {"id", client->id}, {"appId", client->appId},
              {"title", client->title}};
    if (const auto *layer = d->layerSurfaces->find(*root))
      return {{"kind", "layer"},
              {"namespace", layer->surface.nameSpace()},
              {"layer", layerName(layer->surface.current().layer)}};
    return {{"kind", "surface"}};
  };

  // Frame work is the compositor's, shown with each output.
  const auto &frames = d->frameWork;
  Json outputs = Json::array();
  for (const auto &output : d->server->outputs()) {
    const auto &config = output->config();
    const Rect area = output->area();
    outputs.push_back({
        {"name", output->output().name()},
        {"enabled", config.enabled},
        {"width", area.width()},
        {"height", area.height()},
        {"refreshMilliHz", config.mode.refresh},
        {"scale", config.scale},
        {"frames", frames.frames},
        {"slowFrames", frames.slow},
        {"lastFrameWorkUsec", frames.lastUsec},
        {"maxFrameWorkUsec", frames.maxUsec},
    });
  }

  Json layers = Json::array();
  for (const auto &layer : d->layerSurfaces->layers()) {
    const auto &current = layer->surface.current();
    const kwx::Size size = layer->surface.size();
    layers.push_back({
        {"namespace", layer->surface.nameSpace()},
        {"layer", layerName(current.layer)},
        {"mapped", layer->surface.mapped()},
        {"keyboard", keyboardInteractivity(current.keyboard)},
        {"width", size.width()},
        {"height", size.height()},
        {"exclusiveZone", current.exclusiveZone},
        // Whether the layer asked for blur (ext-background-effect-v1).
        {"backgroundBlur", !layer->surface.surface().current().blur.empty()},
    });
  }

  Json processes = Json::array();
  for (const auto &process : processes_)
    if (process)
      processes.push_back({
          {"program", std::filesystem::path(process->program()).filename().string()},
          {"running", process->busy()},
          {"pid", process->busy() ? process->processId() : 0},
      });

  auto &seat = d->input->seat();
  const auto devices = d->input->devices().describe();
  // KrakenWX loads XCURSOR_THEME, or the default theme.
  const auto cursorTheme = environmentValue("XCURSOR_THEME");
  const auto &loop = d->mainLoop->stats();
  const auto uptime = std::chrono::duration_cast<std::chrono::seconds>(
      std::chrono::steady_clock::now() - d->startedAt);
  return {
      {"version", BuildConfig::version},
      {"commit", BuildConfig::commit},
      {"uptimeSeconds", uptime.count()},
      {"renderer", graphicsName(d->server->graphics())},
      {"outputs", outputs},
      {"input",
       {
           {"keyboards", devices["keyboards"]},
           {"pointerDevices", devices["pointerDevices"]},
           {"keyboardFocus", describe(seat.keyboardFocus())},
           {"pointerFocus", describe(seat.pointerFocus())},
           {"pointerGrab", d->input->pointerGrabbed()},
           {"windowPointerOperation",
            d->pointerWindow ? (d->pointerResize ? "resize" : "move") : "none"},
       }},
      {"cursor",
       {
           {"x", d->input->x()},
           {"y", d->input->y()},
           {"image", d->cursorImage},
           {"theme", cursorTheme.empty() ? std::string("default") : cursorTheme},
           {"size", d->input->cursorSize()},
       }},
      {"layers", layers},
      {"animations",
       {
           // 0 when animations are off (preferences or reduced motion).
           {"durationMs",
            windowAnimations_ ? windowAnimations_->animation().duration() : 0},
           {"active", windowAnimations_ ? windowAnimations_->activeCount() : 0},
       }},
      {"windows",
       {
           {"count", clients_.size()},
           {"mapped", std::count_if(clients_.cbegin(), clients_.cend(),
                                    [](const auto &client) {
                                      return client->state.mapped;
                                    })},
       }},
      {"capture",
       {
           {"phase", screenCapture_ ? screenCapture_->phase() : "unavailable"},
           {"last", capture_.last},
           {"error", capture_.error},
       }},
      {"processes", processes},
      {"eventLoop",
       {
           {"dispatches", loop.dispatches},
           {"slowDispatches", loop.slow},
           {"lastDispatchUsec", loop.lastUsec},
           {"maxDispatchUsec", loop.maxUsec},
       }},
      {"protocols",
       {
           {"backgroundEffect", d->backgroundEffects != nullptr},
           {"foreignToplevel", d->foreignToplevels != nullptr},
           {"xdgActivation", d->activation != nullptr},
           {"xdgDecoration", d->decorations != nullptr},
           {"sessionLock", d->lockScreen != nullptr},
           {"sessionLocked", d->sessionLocked()},
           {"extWorkspace", d->workspaceProtocol != nullptr},
           {"imageCapture", d->outputCapture != nullptr},
           {"xwayland", d->x11 && d->x11->xwayland()},
       }},
  };
}

} // namespace LunaDash
