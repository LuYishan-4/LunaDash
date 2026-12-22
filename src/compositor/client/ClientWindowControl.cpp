#include "compositor/client/ClientWindowControl.hpp"
#include "compositor/client/ClientWindow.hpp"
#include "core/text/Text.hpp"

#include <krakenwx/core/Matrix.hpp>
#include <krakenwx/wayland/server/ShellSurfaceTree.hpp>
#include <krakenwx/wayland/server/protocols/LayerShell.hpp>
#include <krakenwx/wayland/xwayland/XWayland.hpp>

#include <algorithm>
#include <cstdint>

namespace LunaDash {
namespace {

using kwx::wayland::XdgPositioner;

// Sends the toplevel what it was last told, if that changed.
void sendConfigure(ClientWindow &client,
                   const kwx::wayland::XdgToplevelConfigure &next) {
  if (!client.toplevel || !clientReady(&client) || next == client.configured)
    return;
  client.configured = next;
  client.toplevel->configure(next);
}

void configureX11(ClientWindow &client, const Rect &rectangle) {
  auto &window = *client.x11;
  const int x = std::clamp(rectangle.x(), -32768, 32767);
  const int y = std::clamp(rectangle.y(), -32768, 32767);
  const int width = std::clamp(rectangle.width(), 1, 65535);
  const int height = std::clamp(rectangle.height(), 1, 65535);
  if (window.x() != x || window.y() != y || window.width() != width ||
      window.height() != height)
    window.configure(x, y, width, height);
  if (window.maximized() != client.state.maximized)
    window.setMaximized(client.state.maximized);
  if (window.fullscreen() != client.state.fullscreen)
    window.setFullscreen(client.state.fullscreen);
  client.layout.lastSize = {width, height};
}

void configureXdg(ClientWindow &client, const Size &size) {
  auto next = client.configured;
  next.width = size.width();
  next.height = size.height();
  next.maximized = client.state.maximized;
  next.fullscreen = client.state.fullscreen;
  next.tiled = client.state.floating || client.state.maximized ||
                       client.state.fullscreen
                   ? 0
                   : XdgPositioner::Top | XdgPositioner::Bottom |
                         XdgPositioner::Left | XdgPositioner::Right;
  client.layout.lastSize = size;
  sendConfigure(client, next);
}

// X11 window types that are not application main windows.
constexpr std::uint32_t kFloatingX11Types =
    kwx::xproto::Dialog | kwx::xproto::Utility | kwx::xproto::Toolbar |
    kwx::xproto::Splash | kwx::xproto::Menu | kwx::xproto::DropdownMenu |
    kwx::xproto::PopupMenu | kwx::xproto::Tooltip | kwx::xproto::Notification |
    kwx::xproto::Combo | kwx::xproto::Dnd;

bool fixedSize(int minWidth, int minHeight, int maxWidth, int maxHeight) {
  return minWidth > 0 && minHeight > 0 && minWidth == maxWidth &&
         minHeight == maxHeight;
}

// Before its first map a window takes what it asks for; once shown, it only
// starts floating (it is not pulled back into the tiles by a new hint).
void updateFloating(ClientWindow &client) {
  const bool floating = clientWantsFloating(client);
  if (!client.layout.initialStateSet)
    client.state.floating = floating;
  else if (floating)
    client.state.floating = true;
}

void readX11Metadata(ClientWindow &client) {
  const auto &window = *client.x11;
  client.title = sanitizedUtf8(window.title());
  client.appId = sanitizedUtf8(window.appClass().empty() ? window.instance()
                                                         : window.appClass());
  client.processId = window.pid();
  client.utility = window.overrideRedirect();
  updateFloating(client);
}

void readXdgMetadata(ClientWindow &client) {
  const auto &toplevel = *client.toplevel;
  client.title = sanitizedUtf8(toplevel.title());
  client.appId = sanitizedUtf8(toplevel.appId());
  client.utility = isUtilityWindow(client.appId);
  updateFloating(client);
}

} // namespace

bool clientReady(const ClientWindow *client) {
  if (!client)
    return false;
  if (client->x11)
    return client->x11->surface() != nullptr;
  return client->toplevel && client->configurable;
}

bool clientIsTransientOf(const ClientWindow *client,
                         const ClientWindow *ancestor, std::size_t maxDepth) {
  if (!client || !ancestor || client == ancestor)
    return false;
  if (client->x11 && ancestor->x11) {
    auto *parent = client->x11->parent();
    for (std::size_t depth = 0; parent && depth < maxDepth; ++depth) {
      if (parent == ancestor->x11)
        return true;
      parent = parent->parent();
    }
    return false;
  }
  if (client->toplevel && ancestor->toplevel) {
    auto *parent = client->toplevel->parent();
    for (std::size_t depth = 0; parent && depth < maxDepth; ++depth) {
      if (parent == ancestor->toplevel)
        return true;
      parent = parent->parent();
    }
  }
  return false;
}

bool clientWantsFloating(const ClientWindow &client) {
  if (client.x11) {
    const auto &window = *client.x11;
    const auto &hints = window.sizeHints();
    return window.overrideRedirect() || window.parent() || window.modal() ||
           (window.windowTypes() & kFloatingX11Types) ||
           fixedSize(hints.minWidth, hints.minHeight, hints.maxWidth,
                     hints.maxHeight);
  }
  if (client.toplevel) {
    const auto &toplevel = *client.toplevel;
    const auto minimum = toplevel.minSize();
    const auto maximum = toplevel.maxSize();
    return toplevel.parent() || toplevel.layerParent() ||
           fixedSize(minimum.width, minimum.height, maximum.width,
                     maximum.height);
  }
  return false;
}

bool clientIsSplash(const ClientWindow &client) {
  return client.x11 && (client.x11->windowTypes() & kwx::xproto::Splash);
}

bool clientIsLayerDialog(const ClientWindow *client) {
  const auto *layer =
      client && client->toplevel ? client->toplevel->layerParent() : nullptr;
  return layer && layer->mapped();
}

void setClientActivated(ClientWindow *client, bool active) {
  if (!client)
    return;
  if (client->x11) {
    client->x11->activate(active);
    return;
  }
  auto next = client->configured;
  next.activated = active;
  sendConfigure(*client, next);
}

void closeClient(ClientWindow *client) {
  if (!client)
    return;
  if (client->x11)
    client->x11->close();
  else if (client->toplevel)
    client->toplevel->close();
}

void setClientMinimizedHint(ClientWindow *client, bool minimized) {
  if (client && client->x11)
    client->x11->setMinimized(minimized);
}

void setClientMaximizedHint(ClientWindow *client, bool maximized) {
  if (!client)
    return;
  if (client->x11) {
    client->x11->setMaximized(maximized);
    return;
  }
  auto next = client->configured;
  next.maximized = maximized;
  sendConfigure(*client, next);
}

void setClientFullscreenHint(ClientWindow *client, bool fullscreen) {
  if (!client)
    return;
  if (client->x11) {
    client->x11->setFullscreen(fullscreen);
    return;
  }
  auto next = client->configured;
  next.fullscreen = fullscreen;
  sendConfigure(*client, next);
}

void setClientResizing(ClientWindow *client, bool resizing) {
  if (!client || !client->toplevel)
    return;
  auto next = client->configured;
  next.resizing = resizing;
  sendConfigure(*client, next);
}

void applyClientContentScale(ClientWindow &client) {
  double scaleX = 1.0;
  double scaleY = 1.0;
  // A resize animation stretches whatever the client last drew to the
  // animated size; it reaches 1:1 as the client's new size arrives.
  if (!client.effects.animatedSize.isEmpty()) {
    const Size shown = clientShownSize(client);
    if (!shown.isEmpty()) {
      scaleX = static_cast<double>(client.effects.animatedSize.width()) /
               shown.width();
      scaleY = static_cast<double>(client.effects.animatedSize.height()) /
               shown.height();
    }
  }
  if (scaleX == client.effects.scaleX && scaleY == client.effects.scaleY)
    return;
  client.effects.scaleX = scaleX;
  client.effects.scaleY = scaleY;
  placeClientContent(client);
}

void placeClientContent(ClientWindow &client) {
  auto *view = client.scene.view();
  if (!view)
    return;
  // The window geometry starts at the window's tree, scaled from there.
  const Rect origin = clientWindowGeometry(client);
  view->setPosition(static_cast<float>(-origin.x()),
                    static_cast<float>(-origin.y()));
  view->setTransform(kwx::Mat4::scale(static_cast<float>(client.effects.scaleX),
                                      static_cast<float>(client.effects.scaleY),
                                      1.0f),
                     static_cast<float>(origin.x()),
                     static_cast<float>(origin.y()));
}

Rect clientWindowGeometry(const ClientWindow &client) {
  if (client.x11)
    return Rect(0, 0, client.x11->width(), client.x11->height());
  if (!client.toplevel)
    return {};
  const kwx::Rect geometry = client.toplevel->xdgSurface().geometry();
  return {geometry.x, geometry.y, geometry.width, geometry.height};
}

void configureClientSurface(ClientWindow *client, const Rect &rectangle) {
  if (!clientReady(client))
    return;
  const Size size(std::max(1, rectangle.width()),
                  std::max(1, rectangle.height()));
  if (client->x11)
    configureX11(*client, Rect(rectangle.x(), rectangle.y(), size.width(),
                               size.height()));
  else
    configureXdg(*client, size);
}

Size clientMinimumSize(const ClientWindow &client) {
  if (client.x11)
    return Size(std::max(0, client.x11->sizeHints().minWidth),
                std::max(0, client.x11->sizeHints().minHeight));
  if (client.toplevel)
    return Size(client.toplevel->minSize().width,
                client.toplevel->minSize().height);
  return Size();
}

Size clientCommittedSize(const ClientWindow &client) {
  return clientWindowGeometry(client).size();
}

Size clientShownSize(const ClientWindow &client) {
  const Size committed = clientCommittedSize(client);
  // Resizing: cut to the animated size, so a larger picture is cropped (and
  // a smaller one stretched) but never squashed.
  if (!client.effects.animatedSize.isEmpty())
    return committed.boundedTo(client.effects.animatedSize);
  const Rect &place = client.layout.geometry;
  if (client.state.floating || !place.isValid())
    return committed;
  return committed.boundedTo(place.size());
}

bool readClientProtocolMetadata(ClientWindow *client) {
  if (!client)
    return false;
  if (client->x11)
    readX11Metadata(*client);
  else if (client->toplevel)
    readXdgMetadata(*client);
  else
    return false;
  return true;
}

bool isUtilityWindow(const std::string &appId) {
  return appId == "io.github.bugaevc.wl-clipboard";
}

} // namespace LunaDash
