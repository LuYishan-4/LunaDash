#include "compositor/client/ClientWindow.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/window/WindowTemplate.hpp"
#include "compositor/window/WindowTuning.hpp"

namespace LunaDash {

void WaylandCompositor::Impl::updateWindowBorder(ClientWindow *client) {
  if (!client || !client->scene.tree || !server)
    return;
  auto &border = client->border;
  auto &tree = *client->scene.tree;
  const bool shown = q->windowTemplate_ && q->windowTemplate_->allowOverlap &&
                     tree.parent() == &server->layers().normal &&
                     client->state.mapped && !client->state.minimized &&
                     !client->state.maximized && !client->state.fullscreen &&
                     !client->utility && !q->overviewShown() &&
                     client->layout.geometry.isValid();
  if (!shown) {
    if (border.outline)
      border.outline->setEnabled(false);
    return;
  }
  if (!border.outline) {
    // Under what the window draws, moving and fading with it.
    border.outline = std::make_unique<kwx::scene::RectNode>(
        tree, 1, 1, kwx::render::Color{0, 0, 0, 0});
    border.outline->setInput(false);
    border.outline->lowerToBottom();
  }
  const int width = WindowTuning::stackingBorderWidth;
  const int radius = windowRadius(*client);
  const auto &color = q->focused_ == client ? borderFocused : borderUnfocused;
  if (radius != border.radius || color != border.color) {
    border.radius = radius;
    border.color = color;
    kwx::scene::Effects effects;
    kwx::scene::Border ring;
    ring.width = static_cast<float>(width);
    ring.color = {color[0], color[1], color[2], color[3]};
    effects.border = ring;
    border.outline->setEffects(std::move(effects));
    const auto outer = static_cast<float>(radius + width);
    border.outline->setCorners({outer, outer, outer, outer});
  }
  // Around the window as it is drawn now, mid-animation included.
  const Size size = client->effects.animatedSize.isValid()
                        ? client->effects.animatedSize
                        : client->layout.geometry.size();
  border.outline->setSize(size.width() + 2 * width, size.height() + 2 * width);
  border.outline->setPosition(static_cast<float>(-width),
                              static_cast<float>(-width));
  border.outline->setEnabled(true);
}

} // namespace LunaDash
