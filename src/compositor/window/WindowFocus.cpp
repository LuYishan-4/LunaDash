#include "compositor/client/ClientWindow.hpp"
#include "compositor/client/ClientWindowControl.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/wayland/WaylandCompositor.hpp"
#include "compositor/window/WindowIcon.hpp"
#include "compositor/window/WindowRules.hpp"
#include "compositor/window/WindowSwitcher.hpp"
#include "compositor/window/WindowTemplate.hpp"
#include "compositor/window/animation/AnimationProfile.hpp"

#include <algorithm>
#include <iterator>
#include <vector>
#include <unistd.h>

namespace LunaDash {

ClientWindow *WaylandCompositor::clientById(int id) const {
  const auto found =
      std::find_if(clients_.begin(), clients_.end(),
                   [id](const auto &client) { return client->id == id; });
  return found == clients_.end() ? nullptr : found->get();
}

void WaylandCompositor::updateClientMetadata(ClientWindow *client) {
  if (!readClientProtocolMetadata(client))
    return;
  client->iconName =
      client->utility ? std::string()
                      : windowIconName(client->appId, client->title);
  // Taskbars see new titles, and X11 windows as they map.
  if (d)
    d->updateForeignToplevel(client);
}

void WaylandCompositor::updateX11Icon(ClientWindow *client) {
  if (!client || !client->x11 || !windowIcons_.isValid())
    return;
  if (!client->iconFile.empty())
    ::unlink(client->iconFile.c_str());
  // A new name each time, so a picture cached by its path is not reused.
  const auto path = windowIcons_.filePath(
      std::to_string(client->id) + "-" +
      std::to_string(++client->iconRevision) + ".png");
  client->iconFile = writeWindowIcon(client->x11->icons(), path) ? path : "";
  scheduleEvents(true);
}

void WaylandCompositor::raiseWithDialogs(ClientWindow *client) {
  if (!client || !client->scene.tree)
    return;
  client->scene.tree->raiseToTop();
  for (const auto &dialog : clients_) {
    if (!dialog->state.floating || !dialog->scene.tree ||
        !dialog->scene.tree->enabled() || (!dialog->toplevel && !dialog->x11))
      continue;
    if (clientIsTransientOf(dialog.get(), client, clients_.size()))
      dialog->scene.tree->raiseToTop();
  }
}

void WaylandCompositor::focus(ClientWindow *client) {
  if (!d || !client || !client->state.mapped || client->state.minimized ||
      client->utility || client->state.workspace != workspace_ ||
      !clientReady(client))
    return;

  ClientWindow *previous = focused_;
  if (focused_ && focused_ != client && clientReady(focused_))
    setClientActivated(focused_, false);

  const bool changed = focused_ != client;
  focused_ = client;

  if (!client->state.fullscreen && client->state.floating &&
      client->layout.hiddenByMaximize) {
    for (const auto &other : clients_)
      if (!other->state.floating &&
          other->state.workspace == client->state.workspace &&
          other->state.maximized)
        setMaximized(other.get(), false);
    arrange();
  }
  if (!client->state.fullscreen && windowTemplate_ &&
      !windowTemplate_->allowOverlap && !client->state.floating &&
      !client->state.maximized &&
      windowLayout_->snapshot(client->state.workspace).maximizedWindow)
    setMaximized(client, true);
  if (!client->state.floating)
    windowLayout_->focus(client->id);

  if (changed && (!client->state.floating || client->state.fullscreen ||
                  (previous && previous->state.fullscreen)))
    arrange();
  if (client->scene.tree)
    raiseWithDialogs(client);
  if (changed && windowAnimations_ && client->scene.tree)
    windowAnimations_->focus(client->scene.tree.get(),
                             animationRectangle(client->layout.geometry));
  if (changed) {
    setClientActivated(client, true);
    d->updateWindowBorder(previous);
    d->updateWindowBorder(client);
  }
  if (changed) {
    d->updateForeignToplevel(previous);
    d->updateForeignToplevel(client);
  }
  // A shell overlay taking the keyboard keeps it, but for its own dialogs.
  if (!d->shellOverlayHasKeyboard() || clientIsLayerDialog(client))
    d->focusSurface(client->surface());
  scheduleEvents(true);
}

void WaylandCompositor::focusNext(int direction) {
  std::vector<ClientWindow *> visible;
  for (const auto &client : clients_)
    if (client->state.mapped && !client->state.minimized && !client->utility &&
        client->state.workspace == workspace_)
      visible.push_back(client.get());
  if (visible.empty()) {
    ClientWindow *previous = focused_;
    if (previous && clientReady(previous))
      setClientActivated(previous, false);
    focused_ = nullptr;
    if (d)
      d->updateForeignToplevel(previous);
    if (d && d->input)
      d->input->focusKeyboard(nullptr);
    return;
  }
  const auto found = std::find(visible.begin(), visible.end(), focused_);
  const auto index =
      found == visible.end() ? std::ptrdiff_t{-1}
                             : std::distance(visible.begin(), found);
  const auto count = static_cast<std::ptrdiff_t>(visible.size());
  focus(visible[static_cast<std::size_t>((index + direction + count) % count)]);
}

void WaylandCompositor::setMaximized(ClientWindow *client, bool maximized) {
  if (!client)
    return;

  // FreeformLayout makes maximization exclusive in a workspace, but that
  // only updates its own entries. Keep the client-side state in sync too;
  // otherwise arrange() can see the old window as maximized and re-apply it
  // while the newly requested window is being configured.
  const bool stacking = windowTemplate_ && windowTemplate_->allowOverlap;
  const bool managed = stacking && !client->state.floating;
  if (maximized && managed) {
    for (const auto &other : clients_) {
      if (other.get() == client || other->state.workspace != client->state.workspace ||
          other->state.floating || !other->state.maximized)
        continue;
      other->state.maximized = false;
      setClientMaximizedHint(other.get(), false);
      if (d)
        d->updateForeignToplevel(other.get());
    }
  }

  // A repeated maximize request is still useful above: it repairs the layout
  // state after another window was previously maximized.
  if (client->state.maximized == maximized && !maximized)
    return;
  if (!client->state.floating) {
    // Its column is still marked if it was maximized when a window joined it.
    if (maximized && !client->state.maximized)
      windowLayout_->setMaximized(client->id, false);
    windowLayout_->setMaximized(client->id, maximized);
  }
  if (client->state.maximized != maximized)
    client->layout.stateTransition = true;
  client->state.maximized = maximized;
  setClientMaximizedHint(client, maximized);
  if (d)
    d->updateForeignToplevel(client);
}

void WaylandCompositor::setFullscreen(ClientWindow *client, bool fullscreen) {
  if (!d || !client || client->state.fullscreen == fullscreen)
    return;

  if (fullscreen) {
    for (const auto &other : clients_) {
      if (other.get() == client ||
          other->state.workspace != client->state.workspace ||
          !other->state.fullscreen)
        continue;
      other->state.fullscreen = false;
      setClientFullscreenHint(other.get(), false);
      d->updateForeignToplevel(other.get());
    }
  }

  client->state.fullscreen = fullscreen;
  client->layout.stateTransition = true;
  setClientFullscreenHint(client, fullscreen);
  d->updateForeignToplevel(client);

  arrange();
  if (fullscreen)
    focus(client);
}

void WaylandCompositor::minimizeClient(ClientWindow *client) {
  if (!client)
    return;
  client->state.minimized = true;
  setClientMinimizedHint(client, true);
  windowLayout_->setMinimized(client->id, true);
}

void WaylandCompositor::synchronizeWindowFocus() {
  const auto target = windowLayout_->snapshot(workspace_).focusedWindow;
  if (target) {
    auto *client = clientById(static_cast<int>(target));
    if (client && client->state.mapped && !client->state.minimized) {
      focus(client);
      return;
    }
  }
  focusNext(1);
}

void WaylandCompositor::animateClose(const ClientWindow &client) {
  if (!windowAnimations_ || !client.scene.tree)
    return;
  if (overview_.tree) {
    // Its preview is what shows, and the others spring into its place.
    if (const auto preview = overview_.previewNodes.find(client.id);
        preview != overview_.previewNodes.end())
      windowAnimations_->close(preview->second.tree.get(), overview_.tree.get());
    overview_.rearranging = true;
  } else {
    windowAnimations_->close(client.scene.tree.get(), &d->layers().animation);
  }
  windowAnimations_->cancel(client.scene.tree.get());
}

void WaylandCompositor::removeClient(ClientWindow *client) {
  if (!client)
    return;
  if (focused_ == client)
    focused_ = nullptr;
  windowSwitcher_->remove(client->id);
  windowLayout_->remove(client->id);
  std::erase_if(clients_,
                [client](const auto &entry) { return entry.get() == client; });
  arrange();
  synchronizeWindowFocus();
  if (lifecycle_.logoutPending && clients_.empty())
    terminateEventLoop(hasProcessFailure() ? 2 : 0);
}

} // namespace LunaDash
