#pragma once

#include "compositor/server/DisplayServer.hpp"

#include "krakenwx/wayland/server/ShellSurfaceTree.hpp"
#include "krakenwx/wayland/server/protocols/LayerShell.hpp"

#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace LunaDash {

// The layer-shell's surfaces (panels, docks, wallpapers, notifications) on
// their outputs: sized and placed by their anchors, margins and exclusive
// zones, in the scene layer they ask for, their popups kept on the output.
class LayerSurfaces {
public:
  // nullptr when the global cannot be made.
  static std::unique_ptr<LayerSurfaces> create(DisplayServer &server);
  ~LayerSurfaces();
  LayerSurfaces(const LayerSurfaces &) = delete;
  LayerSurfaces &operator=(const LayerSurfaces &) = delete;

  // What the exclusive zones leave of `output`, in layout coordinates.
  Rect usableArea(const DisplayServer::Output &output) const;

  // A usable area changed.
  kwx::Signal<> usableAreaChanged;

private:
  struct Layer;
  LayerSurfaces(DisplayServer &server,
                std::unique_ptr<kwx::wayland::LayerShell> shell);
  void add(kwx::wayland::LayerSurface &surface);
  void remove(Layer &layer);
  // Sizes and places the surfaces of `output`, those with exclusive zones
  // first.
  void arrange(DisplayServer::Output &output);
  void arrangeAll();
  kwx::scene::Tree &treeFor(kwx::wayland::LayerState::Layer layer);

  DisplayServer &server_;
  std::unique_ptr<kwx::wayland::LayerShell> shell_;
  std::vector<std::unique_ptr<Layer>> layers_;
  std::map<const DisplayServer::Output *, Rect> usable_;
  kwx::Signal<kwx::wayland::LayerSurface &>::Connection newSurface_;
  kwx::Signal<>::Connection layoutChanged_;
  kwx::Signal<DisplayServer::Output &>::Connection outputRemoved_;
};

} // namespace LunaDash
