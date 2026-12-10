#include "compositor/capture/ScreenCapture.hpp"
#include "compositor/client/ClientWindow.hpp"
#include "compositor/session/SessionTuning.hpp"
#include "compositor/wallpaper/VideoWallpaperPlayer.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/window/animation/WindowAnimation.hpp"
#include "core/log/StallTrace.hpp"

#include <algorithm>

namespace LunaDash {

namespace {

using kwx::wayland::LayerState;
using Layer = LayerSurfaces::Layer;

struct LayerSlideOffset {
  int dx = 0;
  int dy = 0;
};

// Panels slide in from the edge they are anchored to.
LayerSlideOffset layerSlide(const kwx::wayland::LayerSurface &surface) {
  constexpr int distance = 18;
  const auto anchor = surface.current().anchor;
  const bool top = anchor & LayerState::Top;
  const bool bottom = anchor & LayerState::Bottom;
  const bool left = anchor & LayerState::Left;
  const bool right = anchor & LayerState::Right;
  if (top != bottom)
    return {0, top ? -distance : distance};
  if (left != right)
    return {left ? -distance : distance, 0};
  return {};
}

SceneAnimationRectangle layerRectangle(Layer &layer) {
  auto &tree = layer.tree.tree();
  return {static_cast<int>(tree.x()), static_cast<int>(tree.y()),
          layer.surface.size().width(), layer.surface.size().height()};
}

} // namespace

bool WaylandCompositor::Impl::animatesLayer(const Layer &layer) const {
  return q->windowAnimations_ &&
         layer.surface.current().layer != LayerState::Layer::Background &&
         layer.surface.nameSpace() != "selection" &&
         !(q->screenCapture_ && q->screenCapture_->busy());
}

void WaylandCompositor::Impl::watchLayerSurfaces() {
  auto &surfaces = *layerSurfaces;
  connections.add(surfaces.usableAreaChanged.connect([this] {
    relayoutOutputs();
  }));
  connections.add(surfaces.mapped.connect([this](Layer &layer) {
    StallTrace::Section trace("layer map", layer.surface.nameSpace());
    watchShellClient(layer.surface);
    if (layer.surface.current().layer == LayerState::Layer::Background) {
      finishSplash();
      finishShellHold(SessionTuning::shellHoldSettleMs);
    }
    if (animatesLayer(layer)) {
      const auto [dx, dy] = layerSlide(layer.surface);
      q->windowAnimations_->open(&layer.tree.tree(), layerRectangle(layer), dx,
                                 dy);
    }
    if (layer.surface.current().keyboard != LayerState::Keyboard::None)
      focusSurface(&layer.surface.surface());
  }));
  connections.add(surfaces.unmapping.connect([this](Layer &layer) {
    StallTrace::Section trace("layer unmap");
    const bool held = std::erase(heldLayers, &layer.surface) > 0;
    auto &tree = layer.tree.tree();
    if (!held && animatesLayer(layer) && tree.parent()) {
      const auto [dx, dy] = layerSlide(layer.surface);
      q->windowAnimations_->close(&tree, tree.parent(), dx, dy);
    }
    if (q->windowAnimations_)
      q->windowAnimations_->cancel(&tree);
    // After it is gone.
    scheduleCallback(0, [this] {
      releaseShellDialogs();
      restoreLayerFocus();
    });
  }));
  connections.add(surfaces.placed.connect([this](Layer &layer) {
    // A layer still sliding in keeps sliding toward its new place.
    if (q->windowAnimations_)
      q->windowAnimations_->animation().retarget(&layer.tree.tree(),
                                                 layerRectangle(layer));
  }));
  connections.add(surfaces.changed.connect([this](Layer &layer) {
    // The video wallpaper plays beneath the shell's (then transparent)
    // wallpaper and its desktop clock, just above the desktop colour.
    if (q->videoWallpaperSurface(layer.surface)) {
      auto &background = server->background();
      if (background.parent() == layer.tree.tree().parent())
        layer.tree.tree().placeAbove(background);
      else
        layer.tree.tree().lowerToBottom();
    }
    if (layer.surface.mapped())
      restoreLayerFocus();
  }));
  connections.add(surfaces.removed.connect([this] { restoreLayerFocus(); }));
}

bool WaylandCompositor::videoWallpaperSurface(
    const kwx::wayland::LayerSurface &surface) const {
  const pid_t player = videoWallpaper_ ? videoWallpaper_->processId() : -1;
  if (player <= 0)
    return false;
  pid_t pid = 0;
  wl_client_get_credentials(surface.surface().client(), &pid, nullptr, nullptr);
  return pid == player;
}

const kwx::wayland::LayerSurface *
WaylandCompositor::Impl::onDemandLayer(const kwx::wayland::Surface *surface) const {
  if (!surface || !layerSurfaces)
    return nullptr;
  // A popup or subsurface of the layer counts as the layer.
  const kwx::scene::Node *node = input ? input->nodeOf(*surface) : nullptr;
  for (const auto &layer : layerSurfaces->layers()) {
    if (!layer->surface.mapped() ||
        layer->surface.current().keyboard != LayerState::Keyboard::OnDemand)
      continue;
    if (&layer->surface.surface() == surface)
      return &layer->surface;
    for (const auto *tree = node ? node->parent() : nullptr; tree;
         tree = tree->parent())
      if (tree == &layer->tree.tree())
        return &layer->surface;
  }
  return nullptr;
}

bool WaylandCompositor::Impl::shellOverlayHasKeyboard() const {
  if (!layerSurfaces)
    return false;
  return std::ranges::any_of(layerSurfaces->layers(), [](const auto &layer) {
    return layer->surface.mapped() &&
           layer->surface.current().keyboard == LayerState::Keyboard::Exclusive;
  });
}

int WaylandCompositor::Impl::mappedLayerCount() const {
  if (!layerSurfaces)
    return 0;
  return static_cast<int>(std::ranges::count_if(
      layerSurfaces->layers(),
      [](const auto &layer) { return layer->surface.mapped(); }));
}

void WaylandCompositor::Impl::adoptShellDialog(ClientWindow *client) {
  if (!client || client->utility || !shellOverlayHasKeyboard())
    return;
  client->shellDialog = true;
  client->state.floating = true;
}

void WaylandCompositor::Impl::releaseShellDialogs() {
  if (shellOverlayHasKeyboard())
    return;
  for (const auto &client : q->clients_)
    if (client->shellDialog) {
      client->shellDialog = false;
      client->state.floating = false;
    }
}

void WaylandCompositor::Impl::restoreLayerFocus() {
  if (q->lifecycle_.shuttingDown || q->lifecycle_.testStopping || !input)
    return;
  // A dialog the shell opened keeps the keyboard over the overlay that
  // opened it.
  for (auto it = q->clients_.rbegin(); it != q->clients_.rend(); ++it)
    if ((*it)->shellDialog && (*it)->state.mapped && (*it)->surface()) {
      focusSurface((*it)->surface());
      return;
    }
  const Layer *target = nullptr;
  for (const auto &layer : layerSurfaces->layers()) {
    if (!layer->surface.mapped() ||
        layer->surface.current().keyboard != LayerState::Keyboard::Exclusive)
      continue;
    if (!target ||
        layer->surface.current().layer >= target->surface.current().layer)
      target = layer.get();
  }
  if (target)
    focusSurface(&target->surface.surface());
  else if (onDemandLayer(input->seat().keyboardFocus()))
    return;
  else if (q->focused_ && q->focused_->state.mapped &&
           !q->focused_->state.minimized && q->focused_->surface())
    focusSurface(q->focused_->surface());
  else
    input->focusKeyboard(nullptr);
}

} // namespace LunaDash
