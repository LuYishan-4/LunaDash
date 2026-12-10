#include "compositor/client/ClientWindow.hpp"
#include "compositor/client/ClientWindowControl.hpp"
#include "compositor/layout/FreeformLayout.hpp"
#include "compositor/display/HexColor.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/wayland/WaylandCompositor.hpp"
#include "compositor/window/animation/AnimationProfile.hpp"
#include "compositor/window/WindowRules.hpp"
#include "compositor/window/WindowSwitcher.hpp"
#include "compositor/window/WindowTuning.hpp"
#include "config/desktop/DesktopPreferences.hpp"
#include "core/json/JsonAccess.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <ctime>
#include <linux/input-event-codes.h>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace LunaDash {
namespace {

std::uint64_t monotonicNow() {
  timespec now{};
  clock_gettime(CLOCK_MONOTONIC, &now);
  return static_cast<std::uint64_t>(now.tv_sec) * 1000000000ULL +
         static_cast<std::uint64_t>(now.tv_nsec);
}



// The ring around a preview: `width` outside `rect`, none at 0.
void updateFrame(kwx::scene::Tree &parent,
                 std::unique_ptr<kwx::scene::RectNode> &frame, const Rect &rect,
                 int width, const float color[4]) {
  if (!frame && width > 0) {
    frame = std::make_unique<kwx::scene::RectNode>(
        parent, 1, 1, kwx::render::Color{0, 0, 0, 0});
    frame->setInput(false);
  }
  if (!frame)
    return;
  frame->setEnabled(width > 0);
  if (width <= 0)
    return;
  frame->setPosition(static_cast<float>(rect.x() - width),
                     static_cast<float>(rect.y() - width));
  frame->setSize(rect.width() + 2 * width, rect.height() + 2 * width);
  kwx::scene::Effects effects;
  kwx::scene::Border ring;
  ring.width = static_cast<float>(width);
  ring.color = {color[0], color[1], color[2], color[3]};
  effects.border = ring;
  frame->setEffects(std::move(effects));
}

// The windows of the normal layer from the bottom up.
std::vector<ClientWindow *>
stackingOrder(const kwx::scene::Tree &layer,
              const std::vector<std::unique_ptr<ClientWindow>> &clients) {
  std::vector<ClientWindow *> order;
  for (const auto *node : layer.children())
    for (const auto &client : clients)
      if (client->scene.tree.get() == node)
        order.push_back(client.get());
  return order;
}

// Stacking windows spread out so none hides another: each scaled down (never
// up) into its cell of a grid over `area`.
std::vector<Rect> spreadOut(const std::vector<Rect> &windows, const Rect &area) {
  auto places = windowGrid(windows, area, 24);
  for (std::size_t index = 0; index < windows.size(); ++index) {
    const Rect &window = windows[index];
    Rect &cell = places[index];
    const double fit =
        std::min({1.0, static_cast<double>(cell.width()) / std::max(1, window.width()),
                  static_cast<double>(cell.height()) / std::max(1, window.height())});
    Rect fitted(Point(), Size(std::max(1, static_cast<int>(std::lround(window.width() * fit))),
                              std::max(1, static_cast<int>(std::lround(window.height() * fit)))));
    fitted.moveCenter(cell.center());
    cell = fitted;
  }
  return places;
}

Rect interpolated(const Rect &from, const Rect &to, double progress) {
  const auto mix = [progress](int a, int b) {
    return static_cast<int>(std::lround(a + (b - a) * progress));
  };
  return Rect(mix(from.x(), to.x()), mix(from.y(), to.y()),
              std::max(1, mix(from.width(), to.width())),
              std::max(1, mix(from.height(), to.height())));
}

// The size the window is drawn at: what it committed, stretched while a
// resize it has not drawn yet animates.
Size drawnSize(const ClientWindow &client) {
  const Size committed = clientCommittedSize(client);
  if (committed.width() <= 0 || committed.height() <= 0)
    return client.layout.geometry.size();
  return Size(
      static_cast<int>(std::lround(committed.width() * client.effects.scaleX)),
      static_cast<int>(std::lround(committed.height() * client.effects.scaleY)));
}

} // namespace

bool WaylandCompositor::overviewShown() const {
  return overview_.open || overview_.progress > 0.0 || overview_.tree;
}

bool WaylandCompositor::overviewOpen() const { return overview_.open; }

void WaylandCompositor::toggleOverview() {
  if (overview_.open) {
    closeOverview();
    return;
  }
  if (!d || !d->server)
    return;
  if (windowSwitcher_->active())
    finishWindowSwitch(false);
  if (d->pointerWindow)
    d->finishWindowPointer(false);
  const auto preferences = desktopPreferences();
  parseHexColor(jsonString(preferences, "accent"), overview_.accent);
  overview_.open = true;

  d->input->clearPointerFocus();
  overview_.lastStep = monotonicNow();
  overview_.view = workspace_;
  overview_.viewVelocity = 0.0;
  overview_.viewDragged = false;
  d->scheduleFrames();
}

void WaylandCompositor::closeOverview() {
  overview_.open = false;
  overview_.released = overview_.dragging;
  overview_.pressed = 0;
  overview_.dragging = false;
  overview_.viewDragged = false;
  overview_.columnsLeft.clear();
  overview_.hovered = 0;
  overview_.scroll = 0.0;
  overview_.scrollHorizontal = 0.0;
  if (!d)
    return;
  d->scheduleFrames();

  d->schedulePointerRebase();
}

double WaylandCompositor::overviewScale() const {
  return 1.0 + (WindowTuning::overviewZoom - 1.0) * overview_.progress;
}

int WaylandCompositor::overviewBand() const {
  return d->outputSize().height() + WindowTuning::overviewWorkspaceGap;
}

PointF WaylandCompositor::overviewPoint(double x, double y) const {
  const Size output = d->outputSize();
  const double scale = std::max(0.01, overviewScale());
  const double centerX = output.width() / 2.0;
  const double centerY = output.height() / 2.0;
  return {centerX + (x - centerX) / scale,
          centerY + (y - centerY) / scale + overview_.view * overviewBand()};
}

Rect WaylandCompositor::overviewRect(const Rect &rectangle, int workspace) const {
  const Size output = d->outputSize();
  const double scale = overviewScale();
  const double centerX = output.width() / 2.0;
  const double centerY = output.height() / 2.0;
  const double offset =
      (static_cast<double>(workspace) - overview_.view) * overviewBand();
  const double left = centerX + (rectangle.x() - centerX) * scale;
  const double top = centerY + (rectangle.y() + offset - centerY) * scale;
  return Rect(static_cast<int>(std::lround(left)), static_cast<int>(std::lround(top)),
              std::max(1, static_cast<int>(std::lround(rectangle.width() * scale))),
              std::max(1, static_cast<int>(std::lround(rectangle.height() * scale))));
}

const WaylandCompositor::OverviewState::Preview *
WaylandCompositor::overviewPreviewAt(double x, double y) const {
  // The last drawn is on top.
  for (auto it = overview_.previews.rbegin(); it != overview_.previews.rend(); ++it)
    if (x >= it->rect.left() && x <= it->rect.right() &&
        y >= it->rect.top() && y <= it->rect.bottom())
      return &*it;
  return nullptr;
}

int WaylandCompositor::overviewWorkspaceAt(double y) const {
  const int workspace = static_cast<int>(
      std::floor(overviewPoint(0.0, y).y() / overviewBand()));
  return std::clamp(workspace, 0, std::max(0, workspaceCount() - 1));
}

const ClientWindow *WaylandCompositor::overviewAside() const {
  const auto *fullscreen = workspaceFullscreen();
  return fullscreen && steppedAsideFor(*fullscreen) ? fullscreen : nullptr;
}

OverviewTiles WaylandCompositor::overviewTiles(WindowLayout &layout, int workspace,
                                               const Rect &area) const {
  const int width = d->outputSize().width();
  const int height = d->outputSize().height();
  const double progress = std::clamp(overview_.progress, 0.0, 1.0);
  const auto *aside = overviewAside();
  OverviewTiles result;
  for (const auto &placement : layout.presentation(workspace, area)) {
    const auto *client = clientById(static_cast<int>(placement.window));
    if (client && client->state.mapped && !placement.minimized &&
        placement.geometry.isValid())
      result.tiles.push_back({client->id, jsonInt(placement.metadata, "group"),
                              client->state.fullscreen, placement.geometry});
  }
  const auto spread = [&](const ClientWindow &client, const Rect &column) {
    const bool steppedAside = &client == aside;
    const int centred = column.center().x() - width / 2;
    result.spreads.push_back(
        {column,
         Rect(static_cast<int>(
                  std::lround(centred * (steppedAside ? 1.0 : progress))),
              0, width, height),
         steppedAside ? progress : 1.0});
    return result.spreads.back().tile;
  };
  std::vector<std::pair<OverviewTile *, Rect>> fullscreen;
  for (auto &tile : result.tiles)
    if (tile.fullscreen)
      fullscreen.emplace_back(&tile, spread(*clientById(tile.window), tile.rect));
  for (const auto &client : clients_)
    if (client->state.fullscreen && client->state.floating &&
        client->state.mapped && !client->state.minimized && !client->utility &&
        client->state.workspace == workspace)
      spread(*client, floatingGeometry(*client, area));
  for (auto &tile : result.tiles)
    if (!tile.fullscreen)
      tile.rect = result.movedAside(tile.rect);
  for (const auto &[tile, rect] : fullscreen)
    tile->rect = rect;
  if (const auto left = overview_.columnsLeft.find(workspace);
      left != overview_.columnsLeft.end() && !result.tiles.empty())
    result.translate(static_cast<int>(std::lround(left->second)) - result.left());
  return result;
}

void WaylandCompositor::rebuildOverviewPreviews() {
  if (!overview_.tree) {
    if (!overviewShown() || !d || !d->server) {
      overview_.previews.clear();
      return;
    }
    overview_.tree = std::make_unique<kwx::scene::Tree>(d->layers().overview);
  }
  if (!overviewShown()) {
    overview_.previewNodes.clear();
    overview_.dim.reset();
    overview_.tree.reset();
    overview_.previews.clear();
    overview_.tileMotion.clear();
    overview_.rearranging = false;
    return;
  }

  const Size output = d->outputSize();
  // Dim the wallpaper so the windows stand out.
  const kwx::render::Color dim{
      0.0f, 0.0f, 0.0f,
      static_cast<float>(0.35 * std::clamp(overview_.progress, 0.0, 1.0))};
  if (!overview_.dim) {
    overview_.dim = std::make_unique<kwx::scene::RectNode>(
        *overview_.tree, output.width(), output.height(), dim);
    overview_.dim->setInput(false);
  } else {
    overview_.dim->setSize(output.width(), output.height());
    overview_.dim->setColor(dim);
  }

  overview_.previews.clear();

  const double scale = overviewScale();
  const Rect screen(0, 0, output.width(), output.height());
  std::unordered_set<int> visibleWindows;

  // A fullscreen window that stepped aside is hidden at rest: its tile fades
  // out as the overview closes, and the others go back to their own places.
  const ClientWindow *aside = overviewAside();
  const double progress = std::clamp(overview_.progress, 0.0, 1.0);
  const bool stacking = windowTemplate_ && windowTemplate_->allowOverlap;
  const auto previewable = [](const ClientWindow &client) {
    // A window a maximized one hides is not shown either: drawn underneath,
    // it could never be picked.
    return client.state.mapped && !client.state.minimized && !client.utility &&
           !client.layout.hiddenByMaximize && client.scene.tree &&
           client.layout.geometry.isValid();
  };

  const auto draw = [&](ClientWindow *client, const Rect &layout,
                        bool dragged) {
    const Rect rect = overviewRect(layout, client->state.workspace);
    if (!rect.intersects(screen))
      return;
    auto &nodes = overview_.previewNodes[client->id];
    if (!nodes.tree) {
      nodes.tree = std::make_unique<kwx::scene::Tree>(*overview_.tree);
      nodes.tree->setInput(false);
    }
    const Size drawn = drawnSize(*client);
    double scaleX = static_cast<double>(rect.width()) / std::max(1, drawn.width());
    double scaleY = static_cast<double>(rect.height()) / std::max(1, drawn.height());

    Rect shown = rect;
    // Fullscreen and spread-out stacking windows are drawn smaller than they
    // are, scaled into their tile.
    if ((client->state.fullscreen || stacking) &&
        client->layout.geometry.isValid() && layout.isValid()) {
      const auto &source = client->layout.geometry;
      const double fit = std::min(
          static_cast<double>(layout.width()) / source.width(),
          static_cast<double>(layout.height()) / source.height());
      scaleX = scaleY = scale * fit;
      const int contentWidth = static_cast<int>(
          std::lround(source.width() * scaleX));
      const int contentHeight = static_cast<int>(
          std::lround(source.height() * scaleY));
      shown = Rect(rect.x() + (rect.width() - contentWidth) / 2,
                   rect.y() + (rect.height() - contentHeight) / 2, contentWidth,
                   contentHeight);
    }
    auto &tree = *nodes.tree;
    tree.setPosition(static_cast<float>(shown.x()), static_cast<float>(shown.y()));
    tree.setTransform(kwx::Mat4::scale(static_cast<float>(scaleX),
                                       static_cast<float>(scaleY), 1.0f),
                      0.0f, 0.0f);
    if (dragged)
      tree.raiseToTop();
    static const float hover[4] = {1.0f, 1.0f, 1.0f, 0.35f};
    const bool hovered = client->id == overview_.hovered;
    updateFrame(*overview_.tree, nodes.frame, shown,
                client == focused_ ? 3 : hovered ? 2 : 0,
                client == focused_ ? overview_.accent : hover);
    if (nodes.frame)
      nodes.frame->placeBelow(tree);
    visibleWindows.insert(client->id);
    // The window as it is now, with the opacity it is drawn with; one that
    // stepped aside fades as the overview closes.
    nodes.copy.reset();
    nodes.copy = std::make_unique<kwx::scene::Snapshot>(*client->scene.tree, tree);
    nodes.copy->tree().setPosition(0, 0);
    tree.setOpacity(client == aside ? static_cast<float>(progress) : 1.0f);
    overview_.previews.push_back({client->id, client->state.workspace, shown});
  };

  // Workspaces are laid out afresh: what the layout kept of the others from
  // their last pass is stale (a window moved in keeps the place it had), and
  // stale places overlap, so one preview covers another and cannot be picked.
  const Rect area = workArea();
  std::unordered_map<int, OverviewTiles> shownTiles;
  if (overview_.dragging)
    previewOverviewDrop(overview_.stepSeconds, area, shownTiles);
  const auto tilesOf = [&](int workspace) -> const OverviewTiles & {
    auto found = shownTiles.find(workspace);
    if (found == shownTiles.end())
      found = shownTiles
                  .emplace(workspace, overviewTiles(*windowLayout_, workspace, area))
                  .first;
    return found->second;
  };
  std::unordered_set<int> spreading;
  for (const auto &client : clients_)
    if (!stacking && client->state.fullscreen && client->state.mapped &&
        !client->state.minimized && !client->utility)
      spreading.insert(client->state.workspace);

  const auto placedRect = [&](const ClientWindow &client) {
    // Where the window is drawn right now, so a focus move that scrolls
    // the columns animates in the preview too.
    if (!windowAnimations_ || !client.scene.tree)
      return client.layout.geometry;
    const auto frame = windowAnimations_->animation().visualGeometry(
        client.scene.tree.get(), animationRectangle(client.layout.geometry));
    return Rect(frame.left, frame.top, frame.width, frame.height);
  };
  // Stacking: each workspace's windows spread over it, moving out from where
  // they are as the overview opens.
  std::unordered_map<int, Rect> spreadPlaces;
  if (stacking) {
    std::unordered_map<int, std::vector<const ClientWindow *>> byWorkspace;
    for (const auto &client : clients_)
      if (previewable(*client))
        byWorkspace[overview_.dragging && client->id == overview_.pressed
                        ? overview_.drop->workspace
                        : client->state.workspace]
            .push_back(client.get());
    for (const auto &[workspace, windows] : byWorkspace) {
      std::vector<Rect> sizes;
      for (const auto *client : windows)
        sizes.push_back(client->layout.geometry);
      const auto places = spreadOut(sizes, area);
      for (std::size_t index = 0; index < windows.size(); ++index)
        spreadPlaces[windows[index]->id] = places[index];
    }
  }
  const auto layoutRect = [&](const ClientWindow &client) {
    if (const auto place = spreadPlaces.find(client.id); place != spreadPlaces.end())
      return interpolated(placedRect(client), place->second, progress);
    const bool spread = spreading.contains(client.state.workspace);
    if (stacking ||
        (!spread && (client.state.floating ||
                     (!overview_.rearranging &&
                      client.state.workspace == workspace_))))
      return placedRect(client);
    const auto &shown = tilesOf(client.state.workspace);
    if (client.state.floating) {
      if (!client.state.fullscreen)
        return shown.movedAside(placedRect(client));
      const Rect column = floatingGeometry(client, area);
      for (const auto &room : shown.spreads)
        if (room.column == column)
          return room.tile;
    }
    const auto *tile = shown.find(client.id);
    return tile ? tile->rect : placedRect(client);
  };

  const bool animated =
      windowAnimations_ && windowAnimations_->animation().duration() > 0;
  const bool openSettled = overview_.open && overview_.progress >= 1.0;
  const bool released = std::exchange(overview_.released, false);
  std::unordered_set<int> moving;
  // Tiles at rest are where layoutRect() puts them; otherwise they spring
  // there from where they were drawn last. As the overview closes they only
  // catch up with their windows.
  const auto tileRect = [&](const ClientWindow &client, const Rect &place,
                            bool held) {
    const int top = client.state.workspace * overviewBand();
    const auto target = animationRectangle(place.translated(Point(0, top)));
    moving.insert(client.id);
    auto [found, fresh] = overview_.tileMotion.try_emplace(client.id);
    auto &motion = found->second;
    if (fresh || held || !animated ||
        !(overview_.rearranging || stacking ||
          spreading.contains(client.state.workspace))) {
      motion.start(WindowTuning::overviewViewSpring, target, target);
    } else {
      if (openSettled || released)
        motion.retarget(target);
      else
        motion.target = target;
      motion.step(overview_.stepSeconds);
    }
    const auto shown = motion.current();
    return Rect(shown.left, shown.top - top, std::max(1, shown.width),
                std::max(1, shown.height));
  };

  // Drawn in their stacking order, so windows still overlapping as the
  // overview opens or closes keep the one on top.
  std::vector<ClientWindow *> drawOrder =
      stackingOrder(d->layers().normal, clients_);
  for (const auto &client : clients_)
    if (std::ranges::find(drawOrder, client.get()) == drawOrder.end())
      drawOrder.push_back(client.get());
  ClientWindow *dragged = nullptr;
  for (auto *client : drawOrder) {
    if (!previewable(*client))
      continue;
    if (overview_.dragging && client->id == overview_.pressed) {
      dragged = client;
      continue;
    }
    draw(client, tileRect(*client, layoutRect(*client), false), false);
  }
  // The dragged window follows the pointer above the others.
  if (dragged)
    draw(dragged,
         tileRect(*dragged, overviewDraggedRect(dragged->state.workspace), true),
         true);
  std::erase_if(overview_.tileMotion,
                [&](const auto &entry) { return !moving.contains(entry.first); });
  if (!overview_.dragging && windowAnimations_ &&
      windowAnimations_->activeCount() == 0 &&
      std::ranges::all_of(overview_.tileMotion, [](const auto &entry) {
        return entry.second.settled();
      }))
    overview_.rearranging = false;

  std::erase_if(overview_.previewNodes, [&](const auto &entry) {
    return !visibleWindows.contains(entry.first);
  });
}

void WaylandCompositor::advanceOverview(std::uint64_t presentNs) {
  if (!d || !d->server || !overviewShown())
    return;
  const double seconds =
      presentNs > overview_.lastStep
          ? std::min(0.1, static_cast<double>(presentNs - overview_.lastStep) / 1e9)
          : 0.0;
  overview_.lastStep = std::max(overview_.lastStep, presentNs);
  const double target = overview_.open ? 1.0 : 0.0;
  const bool sliding = slideOverviewView(seconds);
  // Let go of the edge, the view comes to rest on the nearest workspace.
  const double rest = overview_.viewDragged ? std::round(overview_.view) : workspace_;
  if (!windowAnimations_ || windowAnimations_->animation().duration() <= 0) {
    overview_.progress = target;
    overview_.velocity = 0.0;
    if (!sliding)
      overview_.view = rest;
    overview_.viewVelocity = 0.0;
  } else {
    double offset = overview_.progress - target;
    stepSceneSpring(offset, overview_.velocity, WindowTuning::overviewSpring, seconds);
    overview_.progress = target + offset;
    if (!sliding) {
      // The view moves in workspaces; the spring settles in pixels.
      const double band = overviewBand();
      double viewOffset = (overview_.view - rest) * band;
      double viewSpeed = overview_.viewVelocity * band;
      stepSceneSpring(viewOffset, viewSpeed, WindowTuning::overviewViewSpring,
                      seconds);
      overview_.view = rest + viewOffset / band;
      overview_.viewVelocity = viewSpeed / band;
      if (std::abs(viewOffset) < WindowTuning::overviewViewSpring.restDistance &&
          std::abs(viewSpeed) < WindowTuning::overviewViewSpring.restSpeed) {
        overview_.view = rest;
        overview_.viewVelocity = 0.0;
      }
    }
  }
  const auto &spring = WindowTuning::overviewSpring;
  const bool settled = std::abs(overview_.progress - target) < spring.restDistance &&
                       std::abs(overview_.velocity) < spring.restSpeed;

  if (!overview_.open && (settled || overview_.progress <= 0.0)) {
    overview_.progress = 0.0;
    overview_.velocity = 0.0;
    overview_.previewNodes.clear();
    overview_.dim.reset();
    overview_.tree.reset();
    overview_.previews.clear();
    overview_.tileMotion.clear();
    overview_.rearranging = false;
    for (auto *layer : {&d->layers().normal, &d->layers().fullscreen,
                        &d->layers().animation})
      layer->setEnabled(true);
    d->schedulePointerRebase();
    return;
  }
  if (overview_.open && settled)
    overview_.progress = 1.0;
  overview_.stepSeconds = seconds;
  for (auto *layer : {&d->layers().normal, &d->layers().fullscreen,
                      &d->layers().animation})
    layer->setEnabled(false);
  rebuildOverviewPreviews();
}

bool WaylandCompositor::pointerOverShell() const {
  double sx = 0.0;
  double sy = 0.0;
  if (!d->input || !d->layerSurfaces)
    return false;
  auto *root = d->input->surfaceAt(d->input->x(), d->input->y(), &sx, &sy);
  while (root && root->subsurface())
    root = root->subsurface()->parent();
  const auto *layer = root ? d->layerSurfaces->find(*root) : nullptr;
  return layer && layer->surface.current().layer >=
                      kwx::wayland::LayerState::Layer::Top;
}

bool WaylandCompositor::overviewPointerMotion() {
  if (!overview_.open || overview_.shellPress ||
      (!overview_.dragging && pointerOverShell()))
    return false;
  d->input->clearPointerFocus();
  if (std::hypot(d->input->x() - overview_.pressX, d->input->y() - overview_.pressY) >
      WindowTuning::overviewDragThreshold)
    beginOverviewDrag();
  const auto *hovered = overviewPreviewAt(d->input->x(), d->input->y());
  overview_.hovered = hovered ? hovered->window : 0;
  d->setCursorImage(overview_.dragging ? "grabbing" : "default");
  return true;
}

void WaylandCompositor::moveClientToWorkspace(ClientWindow *client, int workspace) {
  if (!client || client->utility)
    return;
  client->state.workspace =
      std::clamp(workspace, 0, std::max(0, workspaceCount() - 1));
  windowLayout_->moveToWorkspace(client->id, client->state.workspace);
  arrange();
  synchronizeWindowFocus();
}

bool WaylandCompositor::overviewPointerButton(std::uint32_t button, bool pressed) {
  if (!overview_.open) {
    overview_.shellPress = false;
    return false;
  }
  // The shell (bar, launcher) above the overview gets its press and the
  // matching release, wherever the pointer is released.
  if (pressed && pointerOverShell()) {
    overview_.shellPress = true;
    return false;
  }
  if (!pressed && overview_.shellPress) {
    overview_.shellPress = false;
    return false;
  }
  const double x = d->input->x();
  const double y = d->input->y();
  if (button == BTN_MIDDLE) {
    if (!pressed)
      if (const auto *preview = overviewPreviewAt(x, y))
        closeClient(clientById(preview->window));
    return true;
  }
  if (button != BTN_LEFT)
    return true;
  if (pressed) {
    const auto *preview = overviewPreviewAt(x, y);
    overview_.pressed = preview ? preview->window : 0;
    overview_.pressX = x;
    overview_.pressY = y;
    overview_.dragging = false;
    if (preview) {
      const double scale = overviewScale();
      overview_.grabX = (x - preview->rect.x()) / preview->rect.width();
      overview_.grabY = (y - preview->rect.y()) / preview->rect.height();
      overview_.grabSize =
          Size(static_cast<int>(std::lround(preview->rect.width() / scale)),
               static_cast<int>(std::lround(preview->rect.height() / scale)));
    }
    return true;
  }

  auto *client = clientById(overview_.pressed);
  if (overview_.dragging) {
    dropOverviewWindow(client);
  } else if (client) {
    // A click switches to the window.
    selectWorkspace(client->state.workspace);
    client->state.minimized = false;
    windowLayout_->setMinimized(client->id, false);
    windowLayout_->focus(client->id);
    arrange();
    focus(client);
    closeOverview();
  } else {
    // A click beside the windows switches to that workspace.
    selectWorkspace(overviewWorkspaceAt(y));
    closeOverview();
  }
  overview_.pressed = 0;
  overview_.dragging = false;
  overview_.columnsLeft.clear();
  return true;
}

bool WaylandCompositor::overviewAxis(double delta, bool horizontal,
                                     bool finger) {
  if (!overview_.open || (!overview_.dragging && pointerOverShell()))
    return false;
  auto &scroll = horizontal ? overview_.scrollHorizontal : overview_.scroll;
  (horizontal ? overview_.scroll : overview_.scrollHorizontal) = 0.0;
  // Fingers lifted off the touchpad end their scrolling with a 0.
  scroll = delta == 0.0 ? 0.0 : scroll + delta;
  if (std::abs(scroll) < (finger ? WindowTuning::overviewFingerStep
                                 : WindowTuning::overviewScrollStep))
    return true;
  const int step = scroll > 0 ? 1 : -1;
  scroll = 0.0;
  beginOverviewDrag();
  overview_.edgesWait = overview_.dragging;
  const auto *held = overview_.dragging ? clientById(overview_.pressed) : nullptr;
  if (horizontal && held && windowUsesManagedLayout(*held) &&
      !windowTemplate_->allowOverlap) {
    overview_.columnSteps += step;
    return true;
  }
  if (overview_.viewDragged) {
    settleOverviewView();
    arrange();
    synchronizeWindowFocus();
  }
  if (horizontal)
    runAction(step > 0 ? "focus-column-right" : "focus-column-left");
  else
    selectWorkspace(std::clamp(workspace_ + step, 0, std::max(0, workspaceCount() - 1)));
  return true;
}

} // namespace LunaDash
