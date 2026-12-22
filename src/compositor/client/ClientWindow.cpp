#include "compositor/client/ClientWindow.hpp"

#include <krakenwx/wayland/server/ShellSurfaceTree.hpp>
#include <krakenwx/wayland/server/SurfaceTree.hpp>
#include <krakenwx/wayland/server/protocols/ForeignToplevel.hpp>
#include <krakenwx/wayland/xwayland/XWayland.hpp>

namespace LunaDash {

ClientWindow::ClientWindow() = default;

// The scene goes before the toplevel's objects it shows.
ClientWindow::~ClientWindow() {
  connections.clear();
  foreignRequests.clear();
  foreign.reset();
  scene.xdg.reset();
  scene.x11.reset();
  scene.tree.reset();
}

kwx::scene::Tree *ClientWindow::Scene::content() const {
  if (xdg)
    return &xdg->surfaceTree().tree();
  return x11 ? &x11->tree() : nullptr;
}

kwx::scene::Tree *ClientWindow::Scene::view() const {
  if (xdg)
    return &xdg->tree();
  return x11 ? &x11->tree() : nullptr;
}

kwx::wayland::Surface *ClientWindow::surface() const {
  if (toplevel)
    return &toplevel->xdgSurface().surface();
  return x11 ? x11->surface() : nullptr;
}

} // namespace LunaDash
