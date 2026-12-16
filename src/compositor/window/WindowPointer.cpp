#include "compositor/client/ClientWindow.hpp"
#include "compositor/client/ClientWindowControl.hpp"
#include "compositor/layout/FreeformLayout.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/window/WindowRules.hpp"
#include "compositor/window/WindowTemplate.hpp"
#include "compositor/window/WindowTuning.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <linux/input-event-codes.h>
#include <vector>

namespace LunaDash {
namespace {

// xdg-shell edges.
constexpr std::uint32_t edgeTop = 1, edgeBottom = 2, edgeLeft = 4, edgeRight = 8;

// Stacking: windows overlap and the pointer moves and resizes them freely.
bool freeform(const WindowTemplate *windowTemplate, const ClientWindow &client) {
  return windowTemplate && windowTemplate->allowOverlap &&
         windowTemplate->clientMoveResize && !client.state.floating;
}


std::uint32_t nearestEdges(const Rect &geometry, Point point) {
  std::uint32_t edges = 0;
  if (point.x() < geometry.x() + geometry.width() / 3)
    edges |= edgeLeft;
  else if (point.x() > geometry.right() - geometry.width() / 3)
    edges |= edgeRight;
  if (point.y() < geometry.y() + geometry.height() / 3)
    edges |= edgeTop;
  else if (point.y() > geometry.bottom() - geometry.height() / 3)
    edges |= edgeBottom;
  return edges ? edges : edgeBottom | edgeRight;
}

Rect resizedGeometry(const Rect &start, std::uint32_t edges, Point moved,
                     Size minimum, const Rect &area) {
  int left = start.x(), top = start.y();
  int right = start.x() + start.width(), bottom = start.y() + start.height();
  const int areaRight = area.x() + area.width();
  const int areaBottom = area.y() + area.height();
  if (edges & edgeLeft)
    left = std::clamp(left + moved.x(), std::min(area.x(), right - minimum.width()),
                      right - minimum.width());
  if (edges & edgeRight)
    right = std::clamp(right + moved.x(), left + minimum.width(),
                       std::max(areaRight, left + minimum.width()));
  if (edges & edgeTop)
    top = std::clamp(top + moved.y(), std::min(area.y(), bottom - minimum.height()),
                     bottom - minimum.height());
  if (edges & edgeBottom)
    bottom = std::clamp(bottom + moved.y(), top + minimum.height(),
                        std::max(areaBottom, top + minimum.height()));
  return Rect(left, top, right - left, bottom - top);
}

// `geometry` shifted so that an edge within `distance` of the area's edges or
// of a neighbour's lands on it, like magnetic window borders.
Rect snapped(Rect geometry, const Rect &area, const std::vector<Rect> &others,
             int distance) {
  int bestX = distance + 1, bestY = distance + 1, shiftX = 0, shiftY = 0;
  const auto consider = [](int edge, int target, int &best, int &shift) {
    if (std::abs(target - edge) < best) {
      best = std::abs(target - edge);
      shift = target - edge;
    }
  };
  const int left = geometry.x(), right = geometry.x() + geometry.width();
  const int top = geometry.y(), bottom = geometry.y() + geometry.height();
  consider(left, area.x(), bestX, shiftX);
  consider(right, area.x() + area.width(), bestX, shiftX);
  consider(top, area.y(), bestY, shiftY);
  consider(bottom, area.y() + area.height(), bestY, shiftY);
  for (const auto &other : others) {
    const int otherRight = other.x() + other.width();
    const int otherBottom = other.y() + other.height();
    if (top < otherBottom && bottom > other.y())
      for (const int target : {other.x(), otherRight}) {
        consider(left, target, bestX, shiftX);
        consider(right, target, bestX, shiftX);
      }
    if (left < otherRight && right > other.x())
      for (const int target : {other.y(), otherBottom}) {
        consider(top, target, bestY, shiftY);
        consider(bottom, target, bestY, shiftY);
      }
  }
  geometry.translate(shiftX, shiftY);
  return geometry;
}

// Where a window dragged with the pointer at `cursor` quick-tiles: the left or
// right half (a quarter near a corner), or the top edge alone, which maximizes.
std::uint32_t quickTileEdges(PointF cursor, Size output) {
  const int edge = WindowTuning::quickTileEdge;
  std::uint32_t edges = cursor.x() < edge                   ? edgeLeft
                        : cursor.x() >= output.width() - edge ? edgeRight
                                                              : 0;
  if (!edges)
    return cursor.y() < edge ? edgeTop : 0;
  if (cursor.y() < output.height() / 4.0)
    edges |= edgeTop;
  else if (cursor.y() >= output.height() * 3 / 4.0)
    edges |= edgeBottom;
  return edges;
}

// The layout's slot for `client` on the current workspace.
const WindowPlacement *slotOf(const WorkspaceLayoutSnapshot &snapshot,
                              const ClientWindow &client) {
  for (const auto &slot : snapshot.columns)
    if (slot.window == static_cast<LayoutWindowId>(client.id))
      return &slot;
  return nullptr;
}

} // namespace

void WaylandCompositor::Impl::startWindowPointer(ClientWindow *client,
                                                 uint32_t button, uint32_t edges,
                                                 bool clientGrab) {
  q->focus(client);
  pointerWindow = client->id;
  pointerButton = button;
  pointerClientGrab = clientGrab;
  pointerResizeEdges = edges;
  pointerResize = edges != 0;
  pointerQuickTile = 0;
  const bool stacking = freeform(q->windowTemplate_, *client);
  const auto snapshot = q->windowLayout_->snapshot(client->state.workspace);
  const auto *slot = slotOf(snapshot, *client);
  const bool tiled = stacking && slot && jsonInt(slot->metadata, "tile") != 0;
  // A maximized or tiled stacking window being moved keeps its place until the
  // pointer moves, then goes back to its own size under it.
  pointerRestore = stacking && !pointerResize && (client->state.maximized || tiled);
  if (client->state.maximized && !pointerRestore) {
    q->setMaximized(client, false);
    q->arrange();
  }
  // Resizing a tiled window starts from the tile and leaves it.
  if (tiled && pointerResize) {
    const auto &geometry = client->layout.geometry;
    performWindowLayoutAction(*q->windowLayout_, *q->windowTemplate_, "place",
                              {{"window", client->id}, {"x", geometry.x()},
                               {"y", geometry.y()}, {"width", geometry.width()},
                               {"height", geometry.height()}});
  }
  pointerLast = PointF(input->x(), input->y());
  pointerOrigin = pointerLast;
  pointerStartGeometry = client->layout.geometry;
  pointerTarget = pointerEdge = 0;
  client->layout.manualResize = true;
  setClientResizing(client, pointerResize);
  setCursorImage(pointerResize ? windowResizeCursor(edges) : "grabbing");
}

// Alt and the left button moves the window under the pointer; Alt and the
// right button (or Alt+Shift and the left) resizes it from its nearest edges.
bool WaylandCompositor::Impl::beginWindowPointer(uint32_t button) {
  const auto modifiers = input->seat().keyboard().activeModifiers();
  if ((button != BTN_LEFT && button != BTN_RIGHT) ||
      !(modifiers & kwx::wayland::Keyboard::Alt))
    return false;
  double sx = 0, sy = 0;
  auto *client =
      clientForSurface(input->surfaceAt(input->x(), input->y(), &sx, &sy));
  if (!client || !q->windowTemplate_ ||
      !windowAllowsPointerInteraction(*q->windowTemplate_, *client))
    return false;
  const bool resize = button == BTN_RIGHT ||
                      (modifiers & kwx::wayland::Keyboard::Shift);
  std::uint32_t edges = 0;
  if (resize) {
    const Rect &geometry = client->layout.geometry;
    const Point point = PointF(input->x(), input->y()).toPoint();
    edges = nearestEdges(geometry, point) & resizableEdges(*client);
    // A tile's upper and lower edges only move between rows.
    if (!edges)
      edges = point.x() < geometry.center().x() ? edgeLeft : edgeRight;
  }
  startWindowPointer(client, button, edges, false);
  input->clearPointerFocus();
  return true;
}

bool WaylandCompositor::Impl::beginBorderResize(uint32_t button) {
  ClientWindow *client = nullptr;
  const auto edges =
      button == BTN_LEFT ? resizeEdgesAt(input->x(), input->y(), &client) : 0;
  if (!edges)
    return false;
  startWindowPointer(client, button, edges, false);
  return true;
}

uint32_t
WaylandCompositor::Impl::resizableEdges(const ClientWindow &client) const {
  if (windowAllowsClientMoveResize(*q->windowTemplate_, client))
    return edgeTop | edgeBottom | edgeLeft | edgeRight;
  if (!windowAllowsPointerInteraction(*q->windowTemplate_, client))
    return 0;
  const auto snapshot = q->windowLayout_->snapshot(client.state.workspace);
  const auto *slot = slotOf(snapshot, client);
  return slot ? static_cast<uint32_t>(jsonInt(slot->metadata, "resizeEdges")) : 0;
}

uint32_t WaylandCompositor::Impl::resizeEdgesAt(double x, double y,
                                                ClientWindow **client) const {
  if (!q->windowTemplate_ || !server || q->overviewOpen() ||
      q->pointerOverShell())
    return 0;
  const Point point(static_cast<int>(std::floor(x)),
                    static_cast<int>(std::floor(y)));
  const int border = WindowTuning::resizeBorder;
  const int corner = WindowTuning::resizeCorner;
  // From the top window down: the first window under the pointer has it.
  const auto &windows = server->layers().normal.children();
  for (auto it = windows.rbegin(); it != windows.rend(); ++it) {
    const kwx::scene::Node *node = *it;
    if (!node->enabled())
      continue;
    const auto found = std::find_if(
        q->clients_.begin(), q->clients_.end(), [node](const auto &candidate) {
          return candidate->scene.tree.get() == node;
        });
    if (found == q->clients_.end())
      continue;
    auto *candidate = found->get();
    const Rect geometry = candidate->layout.geometry;
    if (!candidate->state.mapped || candidate->state.minimized ||
        !geometry.isValid())
      continue;
    int inner = 0, outer = border;
    if (!windowAllowsClientMoveResize(*q->windowTemplate_, *candidate)) {
      // Tiles: each takes the gap up to its middle, so the whole gap between
      // two windows drags the split between them.
      const int gap = q->layoutGap();
      inner = std::max(0, (border - gap + 1) / 2);
      outer = std::max(std::min(border, gap + inner), gap / 2 + 1);
    }
    if (geometry.adjusted(border, border, -border, -border).contains(point))
      return 0;
    if (!geometry.adjusted(-outer, -outer, outer, outer).contains(point))
      continue;
    const Rect inside = geometry.adjusted(inner, inner, -inner, -inner);
    std::uint32_t edges = 0;
    if (!candidate->state.maximized && !inside.contains(point) &&
        geometry.adjusted(-outer, -outer, outer, outer).contains(point)) {
      // Past a side, or within `corner` of a corner along the edge beyond it.
      const bool beyondX = point.x() < inside.x() || point.x() > inside.right();
      const bool beyondY = point.y() < inside.y() || point.y() > inside.bottom();
      if (point.x() < inside.x() + (beyondY ? corner : 0))
        edges |= edgeLeft;
      else if (point.x() > inside.right() - (beyondY ? corner : 0))
        edges |= edgeRight;
      if (point.y() < inside.y() + (beyondX ? corner : 0))
        edges |= edgeTop;
      else if (point.y() > inside.bottom() - (beyondX ? corner : 0))
        edges |= edgeBottom;
      edges &= resizableEdges(*candidate);
    }
    if (edges) {
      // A menu over the edge keeps the pointer.
      double sx = 0, sy = 0;
      auto *root = input->surfaceAt(x, y, &sx, &sy);
      while (root && root->subsurface())
        root = root->subsurface()->parent();
      if (root && std::ranges::none_of(q->clients_, [root](const auto &window) {
            return !window->utility && window->surface() == root;
          }))
        return 0;
      *client = candidate;
      return edges;
    }
    if (geometry.contains(point))
      return 0;
  }
  return 0;
}

void WaylandCompositor::Impl::showQuickTile(uint32_t edges, const Rect &outline,
                                            ClientWindow *client) {
  pointerQuickTile = edges;
  showOutline(edges ? outline : Rect(), client);
}

void WaylandCompositor::Impl::showOutline(const Rect &outline,
                                          ClientWindow *client) {
  if (!outline.isValid() || !client || !client->scene.tree || !server) {
    if (quickTileOutline)
      quickTileOutline->setEnabled(false);
    return;
  }
  auto &normal = server->layers().normal;
  if (!quickTileOutline)
    quickTileOutline = std::make_unique<kwx::scene::RectNode>(
        normal, 1, 1, kwx::render::Color{0.3f, 0.3f, 0.3f, 0.3f});
  quickTileOutline->setSize(outline.width(), outline.height());
  quickTileOutline->setPosition(outline.x(), outline.y());
  quickTileOutline->setEnabled(true);
  // Under the window being dragged, above the others.
  if (client->scene.tree->parent() == &normal)
    quickTileOutline->placeBelow(*client->scene.tree);
}

bool WaylandCompositor::Impl::beginClientWindowPointer(ClientWindow *client,
                                                       uint32_t edges) {
  if (!client || !q->windowTemplate_ || pointerWindow || !client->surface())
    return false;
  // A titlebar move works in both tiling and stacking: in tiling it chooses
  // another slot to swap with; a stacking window follows the pointer. Resizing
  // obeys the active template.
  if (edges == 0) {
    if (!windowAllowsPointerInteraction(*q->windowTemplate_, *client))
      return false;
  } else if (!(edges & resizableEdges(*client))) {
    return false;
  }
  // Only while a button is down on the window.
  if (!input->grabButton())
    return false;
  if ((edges & ~15u) || (edges & 3u) == 3u || (edges & 12u) == 12u)
    return false;
  if (edges)
    edges &= resizableEdges(*client);
  startWindowPointer(client, input->grabButton(), edges, true);
  return true;
}

bool WaylandCompositor::Impl::updateWindowPointer() {
  if (!pointerWindow)
    return false;
  const auto found = std::find_if(
      q->clients_.begin(), q->clients_.end(), [this](const auto &c) {
        return c->id == pointerWindow && c->state.mapped;
      });
  if (found == q->clients_.end()) {
    finishWindowPointer(false);
    return true;
  }
  auto *client = found->get();
  const auto configureDragged = [this, client]() {
    const auto snapshot = q->windowLayout_->snapshot(q->workspace_);
    for (const auto &slot : snapshot.columns) {
      bool ownsWindow = slot.window == static_cast<LayoutWindowId>(client->id);
      if (!ownsWindow) {
        for (const auto &member : jsonArray(slot.metadata, "members"))
          if (jsonAsInteger(member) == client->id) {
            ownsWindow = true;
            break;
          }
      }
      if (!ownsWindow)
        continue;
      q->configure(client, slot.geometry);
      return true;
    }
    return false;
  };
  const PointF current(input->x(), input->y());
  const Point delta = (current - pointerLast).toPoint();
  pointerLast = current;
  const Size clientMinimum = clientMinimumSize(*client);
  const Size minimum = clientMinimum.expandedTo(WindowTuning::minimumWindowSize);
  if (client->state.floating) {
    const auto area = q->workArea();
    auto geometry =
        pointerResize
            ? resizedGeometry(pointerStartGeometry, pointerResizeEdges,
                              (current - pointerOrigin).toPoint(), minimum, area)
            : pointerStartGeometry.translated((current - pointerOrigin).toPoint());
    geometry.setSize(geometry.size().boundedTo(area.size()));
    geometry.moveLeft(std::clamp(geometry.x(), area.left(), area.right() - geometry.width() + 1));
    geometry.moveTop(std::clamp(geometry.y(), area.top(), area.bottom() - geometry.height() + 1));
    client->layout.manualGeometry = geometry;
    client->layout.preferredFloatingSize = geometry.size();
    q->configure(client, geometry);
    return true;
  }
  const auto snapshot = q->windowLayout_->snapshot(q->workspace_);
  // The window under the pointer and where on it the dragged one lands: its
  // middle third swaps the two, nearer a side splits it there (pointerEdge,
  // xdg edges). The landing place is outlined under the dragged window.
  const auto updateDropTarget = [this, &snapshot, &current, client] {
    pointerTarget = 0;
    pointerEdge = 0;
    Rect landing;
    for (int index = snapshot.columns.size() - 1; index >= 0; --index) {
      const auto &slot = snapshot.columns[index];
      const Rect g = slot.geometry;
      if (slot.window == static_cast<LayoutWindowId>(pointerWindow) ||
          slot.minimized || !g.isValid() || !g.contains(current.toPoint()))
        continue;
      pointerTarget = static_cast<int>(slot.window);
      const double across = (current.x() - g.x()) / g.width() - 0.5;
      const double down = (current.y() - g.y()) / g.height() - 0.5;
      const int gap = q->layoutGap();
      const int halfWidth = std::max(1, (g.width() - gap) / 2);
      const int halfHeight = std::max(1, (g.height() - gap) / 2);
      if (std::abs(across) < 1.0 / 6 && std::abs(down) < 1.0 / 6) {
        landing = g;
      } else if (std::abs(across) >= std::abs(down)) {
        pointerEdge = across < 0 ? edgeLeft : edgeRight;
        landing = Rect(across < 0 ? g.x() : g.right() + 1 - halfWidth, g.y(),
                       halfWidth, g.height());
      } else {
        pointerEdge = down < 0 ? edgeTop : edgeBottom;
        landing = Rect(g.x(), down < 0 ? g.y() : g.bottom() + 1 - halfHeight,
                       g.width(), halfHeight);
      }
      break;
    }
    showOutline(landing, client);
  };
  if (freeform(q->windowTemplate_, *client)) {
    const auto area = q->workArea();
    if (pointerRestore) {
      if (std::hypot(current.x() - pointerOrigin.x(),
                     current.y() - pointerOrigin.y()) <
          WindowTuning::restoreDragDistance)
        return true;
      // Back to its own size, the pointer as far across it as it was.
      const Rect from = client->layout.geometry;
      const auto *slot = slotOf(snapshot, *client);
      Size size = slot ? slot->geometry.size() : from.size();
      if (slot && jsonInt(slot->metadata, "tile")) {
        size = Size(jsonInt(slot->metadata, "restoreWidth"),
                    jsonInt(slot->metadata, "restoreHeight"));
        performWindowLayoutAction(*q->windowLayout_, *q->windowTemplate_, "tile",
                                  {{"window", client->id}, {"edges", 0}});
      }
      if (client->state.maximized)
        q->setMaximized(client, false);
      if (!size.isValid())
        size = from.size();
      const double across =
          (current.x() - from.x()) / std::max(1, from.width());
      const int left = static_cast<int>(std::lround(current.x() - across * size.width()));
      const int top = std::clamp(from.y(), static_cast<int>(current.y()) - size.height() + 1,
                                 static_cast<int>(current.y()));
      pointerStartGeometry = Rect(left, top, size.width(), size.height());
      pointerOrigin = current;
      pointerRestore = false;
      performWindowLayoutAction(
          *q->windowLayout_, *q->windowTemplate_, "place",
          {{"window", client->id}, {"x", left}, {"y", top},
           {"width", size.width()}, {"height", size.height()}});
      q->arrange();
      return true;
    }
    Rect target;
    if (pointerResize) {
      target = resizedGeometry(pointerStartGeometry, pointerResizeEdges,
                               (current - pointerOrigin).toPoint(), minimum, area);
    } else {
      std::vector<Rect> others;
      for (const auto &slot : snapshot.columns)
        if (slot.window != static_cast<LayoutWindowId>(client->id) &&
            !slot.minimized && slot.geometry.isValid())
          others.push_back(slot.geometry);
      target = snapped(pointerStartGeometry.translated(
                           (current - pointerOrigin).toPoint()),
                       area, others, WindowTuning::snapDistance);
      const auto edges = quickTileEdges(current, outputSize());
      showQuickTile(edges, edges == edgeTop ? area : quickTileRect(area, edges),
                    client);
    }
    performWindowLayoutAction(
        *q->windowLayout_, *q->windowTemplate_, "place",
        {{"window", client->id}, {"x", target.x()}, {"y", target.y()},
         {"width", target.width()}, {"height", target.height()}});
    if (!configureDragged())
      q->arrange();
    return true;
  }
  if (pointerResize) {
    const Point moved = (current - pointerOrigin).toPoint();
    performWindowLayoutAction(
        *q->windowLayout_, *q->windowTemplate_, "resize-edges",
        {{"window", client->id}, {"edges", pointerResizeEdges},
         {"width", pointerStartGeometry.width()},
         {"height", pointerStartGeometry.height()},
         {"dx", moved.x()}, {"dy", moved.y()}});
    q->arrange();
    return true;
  }
  const int active =
      std::count_if(snapshot.columns.begin(), snapshot.columns.end(),
                    [](const auto &c) { return !c.minimized; });
  // A lone tiled window has nowhere to go.
  if (active == 1)
    return true;
  // Tiled: the window follows the pointer above the others; dropped, it
  // springs into its (possibly new) slot.
  if (client->scene.tree) {
    if (!pointerFollowing) {
      if (q->windowAnimations_)
        q->windowAnimations_->cancel(client->scene.tree.get());
      q->raiseWithDialogs(client);
      pointerFollowing = true;
    }
    auto &node = *client->scene.tree;
    node.setPosition(node.x() + delta.x(), node.y() + delta.y());
  }
  updateDropTarget();
  return true;
}

void WaylandCompositor::Impl::finishWindowPointer(bool apply) {
  const int moving = pointerWindow, target = pointerTarget, edge = pointerEdge;
  const auto quickTile = pointerQuickTile;
  pointerTarget = pointerEdge = 0;
  pointerRestore = false;
  showQuickTile(0, {}, nullptr);
  for (const auto &client : q->clients_)
    if (client->id == moving) {
      client->layout.manualResize = false;
      setClientResizing(client.get(), false);
    }
  if (apply && !pointerResize && target && q->windowTemplate_) {
    if (edge)
      performWindowLayoutAction(
          *q->windowLayout_, *q->windowTemplate_, "split-into",
          {{"window", moving}, {"target", target}, {"edges", edge}});
    else
      performWindowLayoutAction(*q->windowLayout_, *q->windowTemplate_, "swap",
                                {{"window", moving}, {"target", target}});
  }
  // Dropped at a screen edge: a stacking window fills that half or quarter,
  // or the screen from the top edge, springing there.
  if (apply && quickTile && !pointerResize) {
    if (auto *client = q->clientById(moving); client && quickTile == edgeTop)
      q->setMaximized(client, true);
    else
      performWindowLayoutAction(*q->windowLayout_, *q->windowTemplate_, "tile",
                                {{"window", moving}, {"edges", quickTile}});
  }
  pointerResize = pointerClientGrab = pointerFollowing = false;
  pointerButton = pointerResizeEdges = 0;
  pointerStartGeometry = {};
  // Release the interactive geometry override before arranging. Dropped,
  // swapped and regrouped windows then use the normal layout transition.
  pointerWindow = 0;
  q->arrange();
  setCursorImage("default");
}
} // namespace LunaDash
