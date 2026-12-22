// The windows that belong to others (dialogs, tool palettes, menus) are
// placed by nkwx-zone: Wine, Proton and CAD programs keep the positions they
// choose, and children move with their parent.
#include "compositor/client/ClientWindow.hpp"
#include "compositor/client/ClientWindowControl.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/wayland/WaylandCompositor.hpp"
#include "compositor/window/WindowTuning.hpp"

#include <krakenwx/wayland/xwayland/XWayland.hpp>

#include <algorithm>

namespace LunaDash {
namespace {

nkwx::Rect toZone(const Rect &rect) {
  return {rect.x(), rect.y(), rect.width(), rect.height()};
}

Rect fromZone(const nkwx::Rect &rect) {
  return Rect(rect.x, rect.y, rect.width, rect.height);
}

} // namespace

void WaylandCompositor::updateZone(const ClientWindow &client) {
  const ClientWindow *parent = nullptr;
  auto role = nkwx::Role::Window;
  if (client.x11) {
    const auto &window = *client.x11;
    if (const auto *owner = window.parent())
      for (const auto &candidate : clients_)
        if (candidate->x11 == owner)
          parent = candidate.get();
    if (window.overrideRedirect())
      role = nkwx::Role::Popup;
    else if (!parent)
      role = nkwx::Role::Window;
    else if (window.modal())
      role = nkwx::Role::Modal;
    else if (window.windowTypes() &
             (kwx::xproto::Utility | kwx::xproto::Toolbar))
      role = nkwx::Role::Tool;
    else
      role = nkwx::Role::Dialog;
  } else if (client.toplevel) {
    if (const auto *owner = client.toplevel->parent())
      for (const auto &candidate : clients_)
        if (candidate->toplevel == owner)
          parent = candidate.get();
    if (parent)
      role = nkwx::Role::Dialog;
  }
  const auto id = static_cast<std::uint64_t>(client.id);
  zones_.add(id, role);
  zones_.setParent(id, parent ? static_cast<std::uint64_t>(parent->id) : 0);
}

bool WaylandCompositor::inZone(const ClientWindow &client) const {
  return zones_.parent(static_cast<std::uint64_t>(client.id)) ||
         (client.x11 && client.x11->overrideRedirect());
}

Rect WaylandCompositor::placeInZone(const ClientWindow &client,
                                    const Rect &requested, bool positioned) {
  return fromZone(zones_.place(static_cast<std::uint64_t>(client.id),
                               toZone(requested), positioned));
}

void WaylandCompositor::openInZone(ClientWindow &client) {
  if (!inZone(client))
    return;
  const auto id = static_cast<std::uint64_t>(client.id);
  if (const auto *parent = clientById(static_cast<int>(zones_.parent(id))))
    client.state.workspace = parent->state.workspace;
  Size size = client.layout.preferredFloatingSize;
  if (!size.isValid())
    size = clientCommittedSize(client);
  if (size.width() <= 0 || size.height() <= 0)
    size = WindowTuning::defaultFloatingSize;
  // Shown again, a window comes back where it was.
  const auto &manual = client.layout.manualGeometry;
  bool positioned = manual.isValid();
  Rect requested(positioned ? manual.topLeft() : Point(0, 0), size);
  if (client.x11) {
    const auto &window = *client.x11;
    const auto &hints = window.sizeHints();
    requested = Rect(window.x(), window.y(), std::max(1, window.width()),
                     std::max(1, window.height()));
    positioned = positioned || window.overrideRedirect() ||
                 hints.userPosition || hints.programPosition;
  }
  client.layout.manualGeometry = placeInZone(client, requested, positioned);
}

void WaylandCompositor::zoneMoved(const ClientWindow &client) {
  zones_.moved(
      static_cast<std::uint64_t>(client.id), toZone(client.layout.geometry),
      [this](std::uint64_t id, nkwx::Rect rect) {
        auto *child = clientById(static_cast<int>(id));
        if (!child)
          return;
        child->layout.manualGeometry = fromZone(rect);
        if (child->state.mapped && child->state.floating &&
            !child->state.minimized && child->state.workspace == workspace_)
          configure(child, child->layout.manualGeometry);
      });
}

void WaylandCompositor::setZoneScreen(const Rect &screen, const Rect &usable) {
  const nkwx::Screen zone{toZone(screen), toZone(usable)};
  zones_.setScreens({&zone, 1});
}

} // namespace LunaDash
