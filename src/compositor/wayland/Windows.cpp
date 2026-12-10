#include "compositor/client/ClientWindow.hpp"
#include "compositor/client/ClientWindowControl.hpp"
#include "compositor/plugins/ExtensionHooks.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/window/WindowRules.hpp"
#include "compositor/window/WindowSwitcher.hpp"
#include "compositor/window/WindowTemplate.hpp"
#include "compositor/window/animation/WindowAnimation.hpp"
#include "core/json/JsonAccess.hpp"
#include "core/log/StallTrace.hpp"

#include <krakenwx/wayland/server/ShellSurfaceTree.hpp>
#include <krakenwx/wayland/server/SurfaceTree.hpp>
#include <krakenwx/wayland/server/protocols/ForeignToplevel.hpp>
#include <krakenwx/wayland/server/protocols/XdgDecoration.hpp>
#include <krakenwx/wayland/xwayland/XWayland.hpp>

#include <algorithm>
#include <unistd.h>

namespace LunaDash {

namespace {

using kwx::wayland::XWaylandSurface;
using kwx::wayland::XdgToplevel;

std::int64_t clientProcess(const kwx::wayland::Surface &surface) {
  pid_t pid = 0;
  wl_client_get_credentials(surface.client(), &pid, nullptr, nullptr);
  return pid;
}

} // namespace

// A window mapped: it joins the layout, takes focus and opens.
void WaylandCompositor::Impl::windowMapped(ClientWindow *client) {
  auto *desktop = q;
  client->state.mapped = true;
  client->layout.pending = false;
  finishSplash();
  desktop->updateClientMetadata(client);
  adoptShellDialog(client);
  client->scene.tree->setEnabled(true);
  updateForeignToplevel(client);
  desktop->arrange();
  if (!client->utility)
    desktop->focus(client);
  updateWindowEffects(client);
  if (desktop->windowAnimations_ && !client->utility)
    desktop->windowAnimations_->open(
        client->scene.tree.get(),
        SceneAnimationRectangle{
            client->layout.geometry.x(), client->layout.geometry.y(),
            client->layout.geometry.width(), client->layout.geometry.height()});
}

// A window unmapped: its last picture closes, and the rest close up.
void WaylandCompositor::Impl::windowUnmapped(ClientWindow *client) {
  auto *desktop = q;
  if (!client->utility)
    desktop->animateClose(*client);
  client->scene.tree->setEnabled(false);
  client->foreignRequests.clear();
  client->foreign.reset();
  client->state.mapped = false;
  client->layout.pending = false;
  client->layout.initialRuleApplied = false;
  client->layout.preferredFloatingSize = {};
  desktop->windowSwitcher_->remove(client->id);
  if (pointerWindow == client->id)
    finishWindowPointer(false);
  desktop->windowLayout_->remove(client->id);
  if (desktop->focused_ == client)
    desktop->focused_ = nullptr;
  desktop->arrange();
  desktop->synchronizeWindowFocus();
}

void WaylandCompositor::Impl::applyInitialRule(ClientWindow *client) {
  if (!client->layout.initialRuleApplied && !client->utility &&
      !client->state.floating) {
    const auto rule = initialWindowRule(
        *q->pluginManager_,
        {{"appId", client->appId}, {"title", client->title}, {"id", client->id}},
        client->state.workspace, client->state.maximized, q->workspaceCount());
    client->state.workspace = jsonInt(rule, "workspace");
    client->state.maximized = jsonBool(rule, "maximized");
  }
  client->layout.initialRuleApplied = true;
}

void WaylandCompositor::Impl::configureInitialToplevel(ClientWindow *client) {
  if (!client || !client->toplevel || !client->configurable)
    return;
  applyDecorationMode(client);
  q->updateClientMetadata(client);
  applyInitialRule(client);
  client->layout.lastSize = {};
  client->layout.pending =
      q->windowTemplate_ && !q->windowTemplate_->allowOverlap &&
      !client->state.floating && !client->utility &&
      !client->state.fullscreen && !client->state.maximized;
  // A tile is configured as arrange() places it; a pre-map maximize or
  // fullscreen request can replace a reserved tile.
  q->arrange();
  if (client->layout.pending && client->layout.lastSize.isValid())
    return;
  const Size size =
      client->state.fullscreen ? outputSize() : q->workArea().size();
  const bool constrained = client->state.fullscreen || client->state.maximized;
  auto next = client->configured;
  next.width = constrained ? std::max(1, size.width()) : 0;
  next.height = constrained ? std::max(1, size.height()) : 0;
  next.maximized = client->state.maximized;
  next.fullscreen = client->state.fullscreen;
  client->configured = next;
  client->toplevel->configure(next);
}

void WaylandCompositor::Impl::addXdgToplevel(XdgToplevel &toplevel) {
  auto owned = std::make_unique<ClientWindow>();
  auto *client = owned.get();
  client->id = q->nextWindowId_++;
  client->toplevel = &toplevel;
  client->state.workspace = q->workspace_;
  client->processId = clientProcess(toplevel.xdgSurface().surface());
  client->scene.tree = std::make_unique<kwx::scene::Tree>(layers().normal);
  client->scene.tree->data = client;
  client->scene.tree->setEnabled(false);
  client->scene.xdg = std::make_unique<kwx::wayland::ShellSurfaceTree>(
      toplevel.xdgSurface(), *client->scene.tree);
  q->clients_.push_back(std::move(owned));
  q->updateClientMetadata(client);

  auto &xdg = toplevel.xdgSurface();
  auto &c = client->connections;
  c.add(xdg.initialCommit.connect([this, client] {
    client->configurable = true;
    configureInitialToplevel(client);
  }));
  c.add(xdg.mapping.connect([this, client] {
    StallTrace::Section trace("window map", client->appId);
    windowMapped(client);
  }));
  c.add(xdg.unmapping.connect([this, client] {
    StallTrace::Section trace("window unmap");
    windowUnmapped(client);
  }));
  // The window geometry moves the surfaces within the window's tree.
  c.add(xdg.committed.connect([client] { placeClientContent(*client); }));
  const auto metadata = [this, client] {
    q->updateClientMetadata(client);
    updateForeignToplevel(client);
    q->arrange();
  };
  c.add(toplevel.titleChanged.connect(metadata));
  c.add(toplevel.appIdChanged.connect(metadata));
  c.add(toplevel.parentChanged.connect([this, client] {
    q->updateClientMetadata(client);
    if (client->state.floating)
      q->windowLayout_->remove(client->id);
    q->arrange();
  }));
  c.add(toplevel.requestMinimize.connect([this, client] {
    if (q->refusesMinimize(*client, true))
      return;
    client->state.minimized = true;
    q->windowLayout_->setMinimized(client->id, true);
    updateForeignToplevel(client);
    q->arrange();
    q->synchronizeWindowFocus();
  }));
  c.add(toplevel.requestMaximize.connect([this, client](bool maximized) {
    if (!client->state.mapped) {
      client->state.maximized = maximized;
      configureInitialToplevel(client);
      return;
    }
    q->setMaximized(client, maximized);
    q->arrange();
    if (client->state.maximized)
      q->focus(client);
  }));
  c.add(toplevel.requestFullscreen.connect(
      [this, client](bool fullscreen, wl_resource *) {
        if (!client->state.mapped) {
          client->state.fullscreen = fullscreen;
          configureInitialToplevel(client);
          return;
        }
        q->setFullscreen(client, fullscreen);
      }));
  c.add(toplevel.requestMove.connect(
      [this, client](wl_resource *seat, std::uint32_t serial) {
        if (input->seat().validatePressSerial(wl_resource_get_client(seat),
                                              serial))
          beginClientWindowPointer(client, 0);
      }));
  c.add(toplevel.requestResize.connect(
      [this, client](wl_resource *seat, std::uint32_t serial,
                     std::uint32_t edges) {
        if (edges && input->seat().validatePressSerial(
                         wl_resource_get_client(seat), serial))
          beginClientWindowPointer(client, edges);
      }));
  c.add(toplevel.destroying.connect([this, client] {
    StallTrace::Section trace("window destroy");
    if (client->state.mapped)
      windowUnmapped(client);
    q->removeClient(client);
  }));
}

void WaylandCompositor::Impl::addX11Window(XWaylandSurface &window) {
  auto owned = std::make_unique<ClientWindow>();
  auto *client = owned.get();
  client->id = q->nextWindowId_++;
  client->type = ClientType::X11;
  client->x11 = &window;
  client->state.workspace = q->workspace_;
  client->processId = window.pid();
  client->state.floating =
      window.overrideRedirect() || window.parent() || window.modal();
  client->utility = window.overrideRedirect();
  client->layout.preferredFloatingSize =
      Size(std::max(1, window.width()), std::max(1, window.height()));
  if (window.overrideRedirect())
    client->layout.manualGeometry =
        Rect(window.x(), window.y(), std::max(1, window.width()),
             std::max(1, window.height()));
  client->scene.tree = std::make_unique<kwx::scene::Tree>(layers().normal);
  client->scene.tree->data = client;
  client->scene.tree->setEnabled(false);
  q->clients_.push_back(std::move(owned));
  q->updateClientMetadata(client);

  auto &c = client->connections;
  // The surface comes and goes with the X11 window's mapping.
  c.add(window.associated.connect([this, client] {
    if (auto *surface = client->x11->surface())
      client->scene.x11 = std::make_unique<kwx::wayland::SurfaceTree>(
          *surface, *client->scene.tree);
  }));
  c.add(window.dissociated.connect([this, client] {
    if (client->state.mapped)
      windowUnmapped(client);
    client->scene.x11.reset();
  }));
  c.add(window.mapping.connect([this, client] {
    StallTrace::Section trace("x11 map", client->appId);
    client->processId = client->x11->pid();
    if (!client->utility)
      q->updateX11Icon(client);
    q->updateClientMetadata(client);
    applyInitialRule(client);
    windowMapped(client);
  }));
  c.add(window.unmapping.connect([this, client] {
    StallTrace::Section trace("x11 unmap");
    if (client->state.mapped)
      windowUnmapped(client);
  }));
  c.add(window.requestConfigure.connect(
      [this, client](const kwx::xproto::Window::ConfigureRequest &request) {
        const Size size(std::max(1, request.width), std::max(1, request.height));
        client->layout.preferredFloatingSize = size;
        if (!client->state.mapped || client->state.floating ||
            client->utility) {
          const Rect requested(request.x, request.y, size.width(),
                               size.height());
          client->layout.manualGeometry = requested;
          client->layout.geometry = requested;
          client->x11->configure(request.x, request.y, size.width(),
                                 size.height());
          client->scene.tree->setPosition(static_cast<float>(request.x),
                                          static_cast<float>(request.y));
          return;
        }
        q->arrange();
        // An explicit request needs a reply even when the layout refuses
        // the size.
        const Rect &placed = client->layout.geometry;
        client->x11->configure(placed.x(), placed.y(),
                               std::max(1, placed.width()),
                               std::max(1, placed.height()));
      }));
  const auto move = [this, client] {
    if (beginClientWindowPointer(client, 0))
      return;
    // Without the pointer held there is nothing to drag: it floats instead.
    client->state.floating = true;
    client->layout.manualGeometry = client->layout.geometry;
    q->arrange();
  };
  c.add(window.requestMove.connect(move));
  c.add(window.requestResize.connect([this, client, move](std::uint32_t edges) {
    if (!edges || !beginClientWindowPointer(client, edges))
      move();
  }));
  c.add(window.requestMinimize.connect([this, client](bool minimized) {
    if (q->refusesMinimize(*client, minimized))
      return;
    client->state.minimized = minimized;
    q->windowLayout_->setMinimized(client->id, minimized);
    updateForeignToplevel(client);
    q->arrange();
    q->synchronizeWindowFocus();
  }));
  c.add(window.requestMaximize.connect([this, client](bool maximized) {
    q->setMaximized(client, maximized);
    if (!client->state.mapped)
      return;
    q->arrange();
    if (client->state.maximized)
      q->focus(client);
  }));
  c.add(window.requestFullscreen.connect(
      [this, client](bool fullscreen) { q->setFullscreen(client, fullscreen); }));
  c.add(window.requestActivate.connect([this, client] {
    if (client->state.mapped)
      q->focus(client);
  }));
  c.add(window.iconChanged.connect([this, client] { q->updateX11Icon(client); }));
  const auto metadata = [this, client] {
    client->processId = client->x11->pid();
    q->updateClientMetadata(client);
    updateForeignToplevel(client);
    if (client->utility) {
      client->state.floating = true;
      client->layout.manualGeometry =
          Rect(client->x11->x(), client->x11->y(),
               std::max(1, client->x11->width()),
               std::max(1, client->x11->height()));
    }
    // Windows still being built (helpers that vanish at once) are laid out
    // when they map.
    if (client->state.mapped)
      q->arrange();
  };
  c.add(window.titleChanged.connect(metadata));
  c.add(window.classChanged.connect(metadata));
  c.add(window.parentChanged.connect(metadata));
  c.add(window.geometryChanged.connect(metadata));
  c.add(window.overrideRedirectChanged.connect(metadata));
  c.add(window.destroying.connect([this, client] {
    StallTrace::Section trace("x11 destroy");
    if (client->state.mapped)
      windowUnmapped(client);
    if (!client->iconFile.empty())
      ::unlink(client->iconFile.c_str());
    q->removeClient(client);
  }));
}

ClientWindow *WaylandCompositor::Impl::clientForSurface(
    const kwx::wayland::Surface *surface) const {
  if (!surface)
    return nullptr;
  // Subsurfaces and popups are drawn in their window's tree.
  for (const auto &client : q->clients_) {
    if (client->surface() == surface)
      return client.get();
  }
  const auto *node = input ? input->nodeOf(*surface) : nullptr;
  for (const auto *tree = node ? node->parent() : nullptr; tree;
       tree = tree->parent())
    if (tree->data)
      for (const auto &client : q->clients_)
        if (client->scene.tree.get() == tree)
          return client.get();
  return nullptr;
}

void WaylandCompositor::Impl::updateForeignToplevel(ClientWindow *client) {
  if (!client || !foreignToplevels)
    return;
  // Taskbars see every mapped window but menus and tooltips.
  if (!client->state.mapped || client->utility) {
    client->foreignRequests.clear();
    client->foreign.reset();
    return;
  }
  if (!client->foreign) {
    client->foreign = foreignToplevels->add();
    auto &handle = *client->foreign;
    const int id = client->id;
    auto &c = client->foreignRequests;
    c.add(handle.requestActivate.connect(
        [this, id](kwx::wayland::Seat &) { q->activateTask(id); }));
    c.add(handle.requestClose.connect([this, id] {
      if (auto *window = q->clientById(id))
        closeClient(window);
    }));
    c.add(handle.requestMinimize.connect([this, id](bool minimized) {
      if (!minimized) {
        q->activateTask(id);
        return;
      }
      if (auto *window = q->clientById(id))
        q->minimizeClient(window);
    }));
    c.add(handle.requestMaximize.connect([this, id](bool maximized) {
      if (auto *window = q->clientById(id)) {
        q->setMaximized(window, maximized);
        q->arrange();
      }
    }));
    c.add(handle.requestFullscreen.connect(
        [this, id](bool fullscreen, kwx::wayland::OutputGlobal *) {
          if (auto *window = q->clientById(id))
            q->setFullscreen(window, fullscreen);
        }));
  }
  auto &handle = *client->foreign;
  handle.setTitle(client->title);
  handle.setAppId(client->appId);
  handle.setActivated(q->focused_ == client && !client->state.minimized);
  handle.setMinimized(client->state.minimized);
  handle.setMaximized(client->state.maximized);
  handle.setFullscreen(client->state.fullscreen);
}

void WaylandCompositor::Impl::watchDecoration(
    kwx::wayland::XdgDecoration &decoration) {
  ClientWindow *client = nullptr;
  for (const auto &window : q->clients_)
    if (window->toplevel == &decoration.toplevel())
      client = window.get();
  if (!client)
    return;
  client->decoration = &decoration;
  auto &c = client->connections;
  c.add(decoration.requestMode.connect(
      [this, client] { applyDecorationMode(client); }));
  c.add(decoration.destroying.connect([client] { client->decoration = nullptr; }));
  applyDecorationMode(client);
}

// Applications draw their own titlebars.
void WaylandCompositor::Impl::applyDecorationMode(ClientWindow *client) {
  if (client && client->decoration && client->configurable)
    client->decoration->setMode(kwx::wayland::XdgDecoration::Mode::ClientSide);
}

// Focus moves only with a token made from input (a click in the asking
// client, or a launch by the compositor); stale and made-up ones are refused.
void WaylandCompositor::Impl::activate(
    const kwx::wayland::XdgActivation::Request &request) {
  if (!request.token.fromInput)
    return;
  auto *target = clientForSurface(&request.surface);
  if (target && target->state.mapped && !target->state.minimized &&
      !target->utility)
    q->focus(target);
}

} // namespace LunaDash
