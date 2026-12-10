#include "compositor/server/LayerSurfaces.hpp"

namespace LunaDash {

using kwx::wayland::LayerState;
using kwx::wayland::LayerSurface;

std::unique_ptr<LayerSurfaces> LayerSurfaces::create(DisplayServer &server) {
  auto shell = kwx::wayland::LayerShell::create(server.display());
  if (!shell)
    return nullptr;
  return std::unique_ptr<LayerSurfaces>(
      new LayerSurfaces(server, std::move(shell)));
}

LayerSurfaces::LayerSurfaces(DisplayServer &server,
                             std::unique_ptr<kwx::wayland::LayerShell> shell)
    : server_(server), shell_(std::move(shell)) {
  newSurface_ = shell_->newSurface.connect(
      [this](LayerSurface &surface) { add(surface); });
  layoutChanged_ = server.layoutChanged.connect([this] { arrangeAll(); });
  outputRemoved_ =
      server.outputRemoved.connect([this](DisplayServer::Output &output) {
        usable_.erase(&output);
        // Its surfaces go with it.
        for (const auto &layer : layers_)
          if (layer->output == &output) {
            layer->output = nullptr;
            layer->tree.tree().setEnabled(false);
            layer->surface.close();
          }
      });
}

LayerSurfaces::~LayerSurfaces() = default;

Rect LayerSurfaces::usableArea(const DisplayServer::Output &output) const {
  const auto it = usable_.find(&output);
  return it != usable_.end() ? it->second : output.area();
}

kwx::scene::Tree &LayerSurfaces::treeFor(LayerState::Layer layer) {
  SceneLayers &layers = server_.layers();
  switch (layer) {
  case LayerState::Layer::Background:
    return layers.background;
  case LayerState::Layer::Bottom:
    return layers.bottom;
  case LayerState::Layer::Top:
    return layers.top;
  case LayerState::Layer::Overlay:
    return layers.overlay;
  }
  return layers.background;
}

void LayerSurfaces::add(LayerSurface &surface) {
  // The output it asked for, else the primary one.
  DisplayServer::Output *output = server_.primaryOutput();
  if (surface.output())
    for (const auto &candidate : server_.outputs())
      if (candidate->global() == surface.output())
        output = candidate.get();
  if (!output || (surface.output() && output->global() != surface.output())) {
    surface.close();
    return;
  }
  auto layer = std::make_unique<Layer>(surface, output,
                                       treeFor(LayerState::Layer::Background));
  Layer *raw = layer.get();
  raw->tree.tree().setEnabled(false);
  raw->initialCommit = surface.initialCommit.connect([this, raw] {
    raw->ready = true;
    raw->layer = raw->surface.current().layer;
    raw->keyboard = raw->surface.current().keyboard;
    raw->tree.tree().reparent(treeFor(raw->layer));
    if (raw->output)
      arrange(*raw->output);
    changed.emit(*raw);
  });
  raw->committed = surface.committed.connect([this, raw] {
    const auto &current = raw->surface.current();
    bool change = false;
    if (current.layer != raw->layer) {
      raw->layer = current.layer;
      raw->tree.tree().reparent(treeFor(current.layer));
      change = true;
    }
    if (current.keyboard != raw->keyboard) {
      raw->keyboard = current.keyboard;
      change = true;
    }
    if (raw->output)
      arrange(*raw->output);
    if (change)
      changed.emit(*raw);
  });
  raw->mapping = surface.mapping.connect([this, raw] {
    raw->tree.tree().setEnabled(raw->output != nullptr);
    if (!raw->output)
      return;
    arrange(*raw->output);
    mapped.emit(*raw);
  });
  raw->unmapping = surface.unmapping.connect([this, raw] {
    unmapping.emit(*raw);
    raw->tree.tree().setEnabled(false);
    // It starts over with an initial commit, and is configured afresh.
    raw->ready = false;
    raw->sent.reset();
    if (raw->output)
      arrange(*raw->output);
  });
  raw->destroying = surface.destroying.connect([this, raw] { remove(*raw); });
  layers_.push_back(std::move(layer));
}

void LayerSurfaces::remove(Layer &layer) {
  DisplayServer::Output *output = layer.output;
  std::erase_if(layers_, [&](const auto &l) { return l.get() == &layer; });
  if (output)
    arrange(*output);
  removed.emit();
}

const LayerSurfaces::Layer *
LayerSurfaces::find(const kwx::wayland::Surface &surface) const {
  for (const auto &layer : layers_)
    if (&layer->surface.surface() == &surface)
      return layer.get();
  return nullptr;
}

void LayerSurfaces::arrange(DisplayServer::Output &output) {
  const Rect area = output.area();
  const kwx::Rect box(area.x(), area.y(), area.width(), area.height());
  kwx::Rect usable = box;
  // Panels reserve their zones before the others are placed, whatever order
  // their clients started in.
  for (const bool exclusive : {true, false})
    for (const auto &layer : layers_) {
      if (layer->output != &output || !layer->ready ||
          (layer->surface.current().exclusiveZone > 0) != exclusive)
        continue;
      const kwx::Rect placed = layer->surface.place(box, usable);
      if (layer->sent != placed.size()) {
        layer->sent = placed.size();
        layer->surface.configure(placed.width(), placed.height());
      }
      layer->tree.tree().setPosition(static_cast<float>(placed.x()),
                                     static_cast<float>(placed.y()));
      // Popups stay on the output.
      layer->tree.setPopupBounds(kwx::Rect(box.x() - placed.x(),
                                           box.y() - placed.y(), box.width(),
                                           box.height()));
      if (layer->surface.mapped())
        this->placed.emit(*layer);
    }
  const Rect next(usable.x(), usable.y(), usable.width(), usable.height());
  const Rect before = usableArea(output);
  usable_[&output] = next;
  if (next != before)
    usableAreaChanged.emit();
}

void LayerSurfaces::arrangeAll() {
  for (const auto &output : server_.outputs())
    arrange(*output);
}

} // namespace LunaDash
