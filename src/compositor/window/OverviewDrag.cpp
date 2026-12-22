#include "compositor/client/ClientWindow.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/wayland/WaylandCompositor.hpp"
#include "compositor/window/WindowRules.hpp"
#include "compositor/window/WindowTuning.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace LunaDash {
namespace {

double edgePush(double position, double extent) {
  constexpr double reach = WindowTuning::overviewDragEdge;
  const double push = position < reach ? position / reach - 1.0
                      : position > extent - reach
                          ? 1.0 - (extent - position) / reach
                          : 0.0;
  return std::clamp(push, -1.0, 1.0);
}

} // namespace

void WaylandCompositor::beginOverviewDrag() {
  if (overview_.dragging || !clientById(overview_.pressed))
    return;
  overview_.dragging = overview_.rearranging = true;
  overview_.drop.reset();
  overview_.columnsLeft.clear();
  overview_.columnSteps = 0;
  overview_.edgesWait = false;
  d->setCursorImage("grabbing");
}

PointF WaylandCompositor::overviewEdgePush() {
  const Size output = d->outputSize();
  const PointF push(edgePush(d->input->x(), output.width()),
                    edgePush(d->input->y(), output.height()));
  if (push.x() == 0.0 && push.y() == 0.0)
    overview_.edgesWait = false;
  return overview_.edgesWait ? PointF(0.0, 0.0) : push;
}

bool WaylandCompositor::slideOverviewView(double seconds) {
  if (!overview_.dragging)
    return false;
  const double push = overviewEdgePush().y();
  if (push == 0.0)
    return false;
  overview_.viewDragged = true;
  overview_.viewVelocity = 0.0;
  overview_.view = std::clamp(
      overview_.view + push * WindowTuning::overviewDragSpeed * seconds /
                           (overviewScale() * overviewBand()),
      0.0, static_cast<double>(workspaceCount() - 1));
  return true;
}

void WaylandCompositor::settleOverviewView() {
  if (std::exchange(overview_.viewDragged, false))
    workspace_ = std::clamp(static_cast<int>(std::lround(overview_.view)), 0,
                            workspaceCount() - 1);
}

Rect WaylandCompositor::overviewDraggedRect(int workspace) const {
  const Size size = overview_.grabSize;
  const PointF pointer = overviewPoint(d->input->x(), d->input->y());
  return Rect(static_cast<int>(std::lround(pointer.x() -
                                           overview_.grabX * size.width())),
              static_cast<int>(std::lround(pointer.y() -
                                           overview_.grabY * size.height() -
                                           workspace * overviewBand())),
              size.width(), size.height());
}

OverviewDrop WaylandCompositor::placeDropped(WindowLayout &layout, int window,
                                             OverviewDrop drop) const {
  layout.moveToWorkspace(window, drop.workspace);
  if (!drop.target)
    return drop;
  const Json beside{
      {"window", window}, {"target", drop.target}, {"after", drop.after}};
  // A full column takes no more windows.
  if (!drop.column &&
      !performWindowLayoutAction(layout, *windowTemplate_, "insert-beside", beside))
    drop.column = true;
  if (drop.column)
    performWindowLayoutAction(layout, *windowTemplate_, "insert-column", beside);
  return drop;
}

void WaylandCompositor::previewOverviewDrop(
    double seconds, const Rect &area,
    std::unordered_map<int, OverviewTiles> &shown) {
  const int steps = std::exchange(overview_.columnSteps, 0);
  const auto *client = clientById(overview_.pressed);
  if (!client)
    return;
  // The wheel's workspace counts at once, not those the view passes on the way.
  const double ahead = overview_.viewDragged
                           ? 0.0
                           : (workspace_ - overview_.view) * overviewBand();
  const int over =
      overviewWorkspaceAt(d->input->y() + ahead * overviewScale());
  const auto without =
      windowUsesManagedLayout(*client) ? windowLayout_->clone() : nullptr;
  if (!without) {
    overview_.drop = {over};
    return;
  }
  const int window = client->id;
  const int source = client->state.workspace;
  auto &drop = overview_.drop;
  auto &columnsLeft = overview_.columnsLeft;
  if (!drop) {
    const auto tiles = overviewTiles(*windowLayout_, source, area);
    drop = dropInPlace(tiles, window, source);
    columnsLeft[source] = tiles.left();
  }
  without->remove(window);
  const auto tilesWith = [&](OverviewDrop &place) {
    const auto with = windowLayout_->clone();
    place = placeDropped(*with, window, place);
    return overviewTiles(*with, place.workspace, area);
  };
  const bool stack = !client->state.fullscreen;
  const Rect dragged = overviewDraggedRect(over).translated(
      Point(0, static_cast<int>(std::lround(ahead))));
  const PointF center(dragged.x() + dragged.width() / 2.0,
                      dragged.y() + dragged.height() / 2.0);

  auto tiles = tilesWith(*drop);
  const auto *landing = tiles.find(window);
  const Rect room = landing ? landing->rect : Rect();
  if (drop->workspace != over) {
    // The room it had closes evenly, and opens evenly where it goes.
    const int gap = layoutGap();
    auto closed = overviewTiles(*without, drop->workspace, area);
    if (landing && drop->target)
      closed.translate(static_cast<int>(std::lround(
          tileCenter(*landing) - dropCenter(closed, *drop, gap))));
    if (closed.tiles.empty())
      columnsLeft.erase(drop->workspace);
    else
      columnsLeft[drop->workspace] = closed.left();
    const auto around = overviewTiles(*without, over, area);
    drop = dropNearest(around, window, center, over, stack);
    tiles = tilesWith(*drop);
    landing = tiles.find(window);
    if (landing && drop->target)
      tiles.translate(static_cast<int>(std::lround(
          dropCenter(around, *drop, gap) - tileCenter(*landing))));
    columnsLeft[over] = tiles.left();
  } else if (center.x() < room.x() || center.x() >= room.x() + room.width() ||
             (!drop->column && (center.y() < room.y() ||
                                center.y() >= room.y() + room.height()))) {
    auto next = dropNearest(tiles, window, center, over, stack);
    auto moved = tilesWith(next);
    // Between columns only those passed move; a column joined or left stays.
    if (!drop->column || !next.column) {
      const auto *before = tiles.find(next.target);
      const auto *after = moved.find(next.target);
      if (before && after)
        moved.translate(before->rect.x() - after->rect.x());
      columnsLeft[over] = moved.left();
    }
    drop = next;
    tiles = std::move(moved);
  }

  if (steps)
    if (auto next = dropAlong(tiles, window, *drop, steps)) {
      // The columns pass below the dragged window, which keeps its room.
      tiles = tilesWith(*next);
      if (const auto *passed = tiles.find(window))
        tiles.translate(
            static_cast<int>(std::lround(center.x() - tileCenter(*passed))));
      columnsLeft[over] = tiles.left();
      drop = next;
    }

  const double push = overviewEdgePush().x();
  if (push != 0.0 && !tiles.tiles.empty()) {
    const int gap = layoutGap();
    const Rect last = tiles.tiles.back().rect;
    const double hidden =
        push > 0.0 ? last.x() + last.width() + gap -
                         overviewPoint(d->outputSize().width(), 0.0).x()
                   : overviewPoint(0.0, 0.0).x() + gap - tiles.left();
    if (hidden > 0.0) {
      const double step =
          std::min(hidden, std::abs(push) * WindowTuning::overviewDragSpeed *
                               seconds / overviewScale());
      auto &left = columnsLeft[over];
      left += push > 0.0 ? -step : step;
      tiles.translate(static_cast<int>(std::lround(left)) - tiles.left());
    }
  }
  if (over != source)
    shown[source] = overviewTiles(*without, source, area);
  shown[over] = std::move(tiles);
}

void WaylandCompositor::dropOverviewWindow(ClientWindow *client) {
  if (!client) {
    // It closed while it was dragged.
    settleOverviewView();
    arrange();
    synchronizeWindowFocus();
    return;
  }
  std::unordered_map<int, OverviewTiles> shown;
  const Rect area = workArea();
  previewOverviewDrop(0.0, area, shown);
  const int current = workspace_;
  settleOverviewView();
  const auto drop = *overview_.drop;
  if (!drop.target && drop.workspace == client->state.workspace &&
      workspace_ == current)
    return;
  client->state.workspace = drop.workspace;
  placeDropped(*windowLayout_, client->id, drop);
  // arrange() sizes the windows of the current workspace only.
  for (const auto &[workspace, tiles] : shown)
    if (workspace != workspace_)
      for (const auto &placement :
           windowLayout_->presentation(workspace, area))
        if (auto *resized = clientById(static_cast<int>(placement.window));
            resized && resized->state.mapped && !resized->state.minimized &&
            !resized->state.fullscreen)
          configure(resized, placement.geometry);
  arrange();
  synchronizeWindowFocus();
}

void WaylandCompositor::overviewWorkspaceRemoved(int workspace) {
  overview_.drop.reset();
  overview_.columnsLeft.clear();
  if (overview_.view <= workspace)
    return;
  // What is on screen stays there; the workspaces before it close up.
  overview_.view -= 1.0;
  for (auto &[window, motion] : overview_.tileMotion)
    motion.target.top -= overviewBand();
}

} // namespace LunaDash
