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

  // One layer surface and where it is shown.
  struct Layer {
    Layer(kwx::wayland::LayerSurface &surface, DisplayServer::Output *output,
          kwx::scene::Tree &parent)
        : surface(surface), output(output), tree(surface, parent) {}

    kwx::wayland::LayerSurface &surface;
    // nullptr once its output went.
    DisplayServer::Output *output;
    kwx::wayland::ShellSurfaceTree tree;
    // It committed its first state, so it can be configured.
    bool ready = false;
    kwx::wayland::LayerState::Layer layer =
        kwx::wayland::LayerState::Layer::Background;
    kwx::wayland::LayerState::Keyboard keyboard =
        kwx::wayland::LayerState::Keyboard::None;
    // The size last configured.
    std::optional<kwx::Size> sent;
    kwx::Signal<>::Connection initialCommit;
    kwx::Signal<>::Connection committed;
    kwx::Signal<>::Connection mapping;
    kwx::Signal<>::Connection unmapping;
    kwx::Signal<>::Connection destroying;
  };

  // What the exclusive zones leave of `output`, in layout coordinates.
  Rect usableArea(const DisplayServer::Output &output) const;
  // In the order they came.
  const std::vector<std::unique_ptr<Layer>> &layers() const { return layers_; }
  // The layer `surface` is the surface of, or nullptr.
  const Layer *find(const kwx::wayland::Surface &surface) const;

  // A usable area changed.
  kwx::Signal<> usableAreaChanged;
  // A surface was mapped, and placed.
  kwx::Signal<Layer &> mapped;
  // A surface is about to be unmapped: it still shows its last picture.
  kwx::Signal<Layer &> unmapping;
  // A surface moved to another scene layer (it is on top of it now) or
  // changed how it takes the keyboard.
  kwx::Signal<Layer &> changed;
  // A mapped surface was placed again.
  kwx::Signal<Layer &> placed;
  // A surface went.
  kwx::Signal<> removed;

private:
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
