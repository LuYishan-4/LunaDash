#include "compositor/client/ClientWindow.hpp"
#include "compositor/client/ClientWindowControl.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/window/animation/WindowAnimation.hpp"

#include <algorithm>
#include <cmath>

namespace LunaDash {

namespace {

using kwx::wayland::LayerState;

// Panels round their glass; a layer filling the screen does not.
int layerBlurRadius(const LayerState &state) {
  constexpr std::uint32_t edges = LayerState::Top | LayerState::Bottom |
                                  LayerState::Left | LayerState::Right;
  const bool fillsOutput = (state.anchor & edges) == edges &&
                           state.marginTop == 0 && state.marginRight == 0 &&
                           state.marginBottom == 0 && state.marginLeft == 0;
  return fillsOutput ? 0 : 24;
}

kwx::render::Corners corners(int radius) {
  const auto r = static_cast<float>(radius);
  return {r, r, r, r};
}

} // namespace

void WaylandCompositor::Impl::configureGlass(bool enabled, int radius) {
  radius = std::clamp(radius, 0, 32);
  std::optional<kwx::scene::Blur> next;
  if (enabled && radius > 0) {
    // Dual Kawase reaches about offset × 2^passes.
    kwx::scene::Blur blur;
    blur.passes = std::clamp(
        static_cast<int>(std::lround(std::log2(radius / blur.offset))), 1, 5);
    blur.offset = static_cast<float>(radius) / static_cast<float>(1 << blur.passes);
    next = blur;
  }
  const bool same = next.has_value() == glass.has_value() &&
                    (!next || (next->passes == glass->passes &&
                               next->offset == glass->offset));
  if (same)
    return;
  glass = next;
  ++glassGeneration;
  scheduleFrames();
}

int WaylandCompositor::Impl::windowRadius(const ClientWindow &client) const {
  if (!client.state.mapped || client.state.fullscreen || client.utility)
    return 0;
  const Size size = client.layout.geometry.size();
  return std::max(0, std::min({16, size.width() / 2, size.height() / 2}));
}

void WaylandCompositor::Impl::updateWindowEffects(ClientWindow *client) {
  auto *content = client ? client->scene.content() : nullptr;
  if (!content)
    return;
  auto &applied = client->effects;
  const bool plain =
      !client->state.mapped || client->state.fullscreen || client->utility;
  // Clipped to the window geometry, which hides client-side shadows, and a
  // tile to its place.
  Rect window = clientWindowGeometry(*client);
  window.setSize(clientShownSize(*client));
  const std::optional<kwx::render::Box> clip =
      plain || window.isEmpty()
          ? std::nullopt
          : std::optional<kwx::render::Box>(kwx::render::Box{
                static_cast<float>(window.x()), static_cast<float>(window.y()),
                static_cast<float>(window.width()),
                static_cast<float>(window.height())});
  const int radius = windowRadius(*client);
  const auto sameBox = [](const auto &a, const auto &b) {
    return a.has_value() == b.has_value() &&
           (!a || (a->x == b->x && a->y == b->y && a->width == b->width &&
                   a->height == b->height));
  };
  if (!sameBox(clip, applied.clip) || radius != applied.radius) {
    content->setClip(clip);
    content->setCorners(corners(clip ? radius : 0));
    applied.clip = clip;
    applied.radius = radius;
  }
  const bool glassy = !plain && glass.has_value();
  // The focused window's frame, inside its edge and round its corners.
  const auto frame = !plain && client == q->focused_ ? focusFrame : std::nullopt;
  const auto sameColor = [](const auto &a, const auto &b) {
    return a.has_value() == b.has_value() &&
           (!a || (a->r == b->r && a->g == b->g && a->b == b->b && a->a == b->a));
  };
  if (glassy != applied.glass || applied.glassGeneration != glassGeneration ||
      !sameColor(frame, applied.frame)) {
    kwx::scene::Effects effects = content->effects();
    effects.backdrop = glassy ? glass : std::nullopt;
    effects.border.reset();
    if (frame) {
      kwx::scene::Border border;
      border.width = 2;
      border.color = *frame;
      effects.border = border;
    }
    content->setEffects(std::move(effects));
    applied.glass = glassy;
    applied.glassGeneration = glassGeneration;
    applied.frame = frame;
  }
  // The animation owns the window tree's opacity; the steady opacity goes
  // on what the window draws.
  const float opacity = plain || eyeCareActive ? 1.0f : steadyWindowOpacity;
  if (content->opacity() != opacity)
    content->setOpacity(opacity);
}

void WaylandCompositor::Impl::updateWindowEffects() {
  for (const auto &client : q->clients_)
    updateWindowEffects(client.get());
  if (!layerSurfaces)
    return;
  // Layer surfaces that ask for blur behind them get the glass, in their
  // shape.
  for (const auto &layer : layerSurfaces->layers()) {
    auto &tree = layer->tree.surfaceTree().tree();
    const bool wanted = glass && layer->surface.mapped() &&
                        !layer->surface.surface().current().blur.empty();
    const auto &effects = tree.effects();
    if (!wanted) {
      if (effects.backdrop) {
        auto none = effects;
        none.backdrop.reset();
        tree.setEffects(std::move(none));
      }
      continue;
    }
    const kwx::Size size = layer->surface.size();
    const std::optional<kwx::render::Box> clip(kwx::render::Box{
        0, 0, static_cast<float>(size.width),
        static_cast<float>(size.height)});
    tree.setClip(clip);
    tree.setCorners(corners(layerBlurRadius(layer->surface.current())));
    if (!effects.backdrop || effects.backdrop->passes != glass->passes ||
        effects.backdrop->offset != glass->offset) {
      auto next = effects;
      next.backdrop = glass;
      tree.setEffects(std::move(next));
    }
  }
}

} // namespace LunaDash
