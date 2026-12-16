#include "compositor/layout/DwindleLayout.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <unordered_set>

namespace LunaDash {
namespace {

// xdg edges.
constexpr std::uint32_t kTop = 1, kBottom = 2, kLeft = 4, kRight = 8;
// No split leaves a side smaller than this share or these pixels.
constexpr double kMinimumRatio = 0.05;
constexpr int kMinimumSide = 120;

// A leaf is a window; any other node splits its rectangle between two
// children, side by side or one above the other.
struct Node {
  LayoutWindowId window = 0;
  bool stacked = false;
  double ratio = 0.5;
  std::unique_ptr<Node> first;
  std::unique_ptr<Node> second;
  Node *parent = nullptr;
  // Where it was last laid out.
  Rect rect;

  bool leaf() const { return window != 0; }
};

std::unique_ptr<Node> copy(const Node &node, Node *parent) {
  auto result = std::make_unique<Node>();
  result->window = node.window;
  result->stacked = node.stacked;
  result->ratio = node.ratio;
  result->parent = parent;
  result->rect = node.rect;
  if (node.first)
    result->first = copy(*node.first, result.get());
  if (node.second)
    result->second = copy(*node.second, result.get());
  return result;
}

struct Workspace {
  std::unique_ptr<Node> root;
  LayoutWindowId focused = 0;
  LayoutWindowId maximized = 0;
  std::unordered_set<LayoutWindowId> minimized;
  // The area of the last layout, which a maximized window covers.
  Rect area;
};

Node *findLeaf(Node *node, LayoutWindowId window) {
  if (!node)
    return nullptr;
  if (node->leaf())
    return node->window == window ? node : nullptr;
  if (Node *found = findLeaf(node->first.get(), window))
    return found;
  return findLeaf(node->second.get(), window);
}

template <typename Visit> void forEachLeaf(Node *node, Visit &&visit) {
  if (!node)
    return;
  if (node->leaf()) {
    visit(*node);
    return;
  }
  forEachLeaf(node->first.get(), visit);
  forEachLeaf(node->second.get(), visit);
}

bool shown(const Node &node, const Workspace &workspace) {
  if (node.leaf())
    return !workspace.minimized.contains(node.window);
  return shown(*node.first, workspace) || shown(*node.second, workspace);
}

// The first window shown under `node`, or 0.
LayoutWindowId firstShown(Node *node, const Workspace &workspace) {
  LayoutWindowId found = 0;
  forEachLeaf(node, [&](Node &leaf) {
    if (!found && !workspace.minimized.contains(leaf.window))
      found = leaf.window;
  });
  return found;
}

// Lays `node` out over `rect`: a split whose side shows nothing gives the
// other side all of it.
void place(Node &node, const Rect &rect, const Workspace &workspace, int gap) {
  node.rect = rect;
  if (node.leaf())
    return;
  const bool firstShows = shown(*node.first, workspace);
  const bool secondShows = shown(*node.second, workspace);
  if (!firstShows || !secondShows) {
    place(*(firstShows ? node.first : node.second), rect, workspace, gap);
    // Keeps a place for the hidden side, for when it comes back.
    (firstShows ? node.second : node.first)->rect = rect;
    return;
  }
  const int length = node.stacked ? rect.height() : rect.width();
  const int available = std::max(2, length - gap);
  const int head = std::clamp(
      static_cast<int>(std::lround(available * node.ratio)), 1, available - 1);
  if (node.stacked) {
    place(*node.first, Rect(rect.x(), rect.y(), rect.width(), head), workspace,
          gap);
    place(*node.second,
          Rect(rect.x(), rect.y() + head + gap, rect.width(), available - head),
          workspace, gap);
  } else {
    place(*node.first, Rect(rect.x(), rect.y(), head, rect.height()), workspace,
          gap);
    place(*node.second,
          Rect(rect.x() + head + gap, rect.y(), available - head, rect.height()),
          workspace, gap);
  }
}

bool inside(const Node *node, const Node *ancestor) {
  for (; node; node = node->parent)
    if (node == ancestor)
      return true;
  return false;
}

// The nearest split above `leaf` that has it on `edge`'s side and shows both
// sides: the split that edge belongs to.
Node *splitAt(Node *leaf, std::uint32_t edge, const Workspace &workspace) {
  const bool stacked = edge == kTop || edge == kBottom;
  const bool inFirst = edge == kRight || edge == kBottom;
  for (Node *child = leaf, *node = leaf->parent; node;
       child = node, node = node->parent) {
    if (node->stacked != stacked ||
        (node->first.get() == child) != inFirst)
      continue;
    if (shown(*node->first, workspace) && shown(*node->second, workspace))
      return node;
  }
  return nullptr;
}

std::uint32_t resizeEdges(Node *leaf, const Workspace &workspace) {
  std::uint32_t edges = 0;
  for (const std::uint32_t edge : {kTop, kBottom, kLeft, kRight})
    if (splitAt(leaf, edge, workspace))
      edges |= edge;
  return edges;
}

// The window shown nearest `from` towards (dx, dy): beyond its edge in that
// direction, overlapping it across if one does.
LayoutWindowId neighbour(Workspace &workspace, LayoutWindowId from, int dx,
                         int dy) {
  Node *origin = findLeaf(workspace.root.get(), from);
  if (!origin || (dx == 0 && dy == 0))
    return 0;
  const Rect a = origin->rect;
  LayoutWindowId best = 0;
  long bestScore = std::numeric_limits<long>::max();
  forEachLeaf(workspace.root.get(), [&](Node &leaf) {
    if (leaf.window == from || workspace.minimized.contains(leaf.window))
      return;
    const Rect b = leaf.rect;
    long along = 0, across = 0;
    bool overlaps = false;
    if (dx != 0) {
      along = dx > 0 ? b.left() - a.right() : a.left() - b.right();
      overlaps = b.top() <= a.bottom() && b.bottom() >= a.top();
      across = std::abs(b.center().y() - a.center().y());
    } else {
      along = dy > 0 ? b.top() - a.bottom() : a.top() - b.bottom();
      overlaps = b.left() <= a.right() && b.right() >= a.left();
      across = std::abs(b.center().x() - a.center().x());
    }
    if (along <= 0)
      return;
    // Those overlapping across come first; then the nearest.
    const long score = (overlaps ? 0 : 1'000'000L) + along * 4 + across;
    if (score < bestScore) {
      bestScore = score;
      best = leaf.window;
    }
  });
  return best;
}

} // namespace

class DwindleLayout::Impl {
public:
  std::map<LayoutWorkspaceId, Workspace> workspaces;
  int gap = 12;

  // The workspace holding `window`, or null.
  Workspace *owner(LayoutWindowId window, LayoutWorkspaceId *id = nullptr) {
    for (auto &[workspaceId, workspace] : workspaces)
      if (findLeaf(workspace.root.get(), window)) {
        if (id)
          *id = workspaceId;
        return &workspace;
      }
    return nullptr;
  }

  // Splits `target` (the focused or last window when null) for `window`: on
  // `edges`' side, or along its longer side with `window` after it.
  void add(Workspace &workspace, LayoutWindowId window, Node *target,
           std::uint32_t edges) {
    if (!workspace.root) {
      workspace.root = std::make_unique<Node>();
      workspace.root->window = window;
      return;
    }
    if (!target) {
      target = findLeaf(workspace.root.get(), workspace.focused);
      if (!target || workspace.minimized.contains(target->window)) {
        target = nullptr;
        forEachLeaf(workspace.root.get(), [&](Node &leaf) {
          if (!workspace.minimized.contains(leaf.window))
            target = &leaf;
        });
      }
      if (!target)
        target = findLeaf(workspace.root.get(), firstLeaf(workspace));
    }
    auto kept = std::make_unique<Node>();
    kept->window = target->window;
    kept->rect = target->rect;
    auto added = std::make_unique<Node>();
    added->window = window;
    added->rect = target->rect;
    const bool before = edges & (kTop | kLeft);
    target->stacked = edges ? (edges & (kTop | kBottom)) != 0
                            : target->rect.height() > target->rect.width();
    target->ratio = 0.5;
    target->window = 0;
    kept->parent = added->parent = target;
    target->first = before ? std::move(added) : std::move(kept);
    target->second = before ? std::move(kept) : std::move(added);
  }

  static LayoutWindowId firstLeaf(Workspace &workspace) {
    LayoutWindowId found = 0;
    forEachLeaf(workspace.root.get(), [&](Node &leaf) {
      if (!found)
        found = leaf.window;
    });
    return found;
  }

  // Takes `window` out of the tree; its sibling takes the split's place.
  void take(Workspace &workspace, LayoutWindowId window) {
    Node *leaf = findLeaf(workspace.root.get(), window);
    if (!leaf)
      return;
    Node *split = leaf->parent;
    if (!split) {
      workspace.root.reset();
    } else {
      auto sibling = split->first.get() == leaf ? std::move(split->second)
                                                : std::move(split->first);
      split->window = sibling->window;
      split->stacked = sibling->stacked;
      split->ratio = sibling->ratio;
      split->first = std::move(sibling->first);
      split->second = std::move(sibling->second);
      for (Node *child : {split->first.get(), split->second.get()})
        if (child)
          child->parent = split;
    }
    workspace.minimized.erase(window);
    if (workspace.maximized == window)
      workspace.maximized = 0;
    if (workspace.focused == window)
      workspace.focused = split ? firstShown(split, workspace)
                                : firstShown(workspace.root.get(), workspace);
  }

  std::vector<WindowPlacement> placements(LayoutWorkspaceId id,
                                          bool overlayMaximized) const {
    std::vector<WindowPlacement> result;
    const auto found = workspaces.find(id);
    if (found == workspaces.end())
      return result;
    const Workspace &workspace = found->second;
    int group = 0;
    forEachLeaf(workspace.root.get(), [&](Node &leaf) {
      const bool minimized = workspace.minimized.contains(leaf.window);
      const bool maximized = workspace.maximized == leaf.window && !minimized;
      WindowPlacement placement;
      placement.window = leaf.window;
      placement.minimized = minimized;
      placement.focused = workspace.focused == leaf.window;
      placement.maximized = maximized;
      placement.hiddenByMaximize =
          workspace.maximized && !maximized && !minimized;
      placement.geometry =
          maximized && overlayMaximized && workspace.area.isValid()
              ? workspace.area
              : leaf.rect;
      placement.width = placement.geometry.width();
      // Each window is a group of its own (the overview's columns).
      placement.metadata = {
          {"group", group},
          {"row", 0},
          {"members", Json::array({static_cast<std::int64_t>(leaf.window)})},
          {"resizeEdges",
           minimized || maximized
               ? 0
               : static_cast<int>(resizeEdges(&leaf, workspace))}};
      ++group;
      result.push_back(std::move(placement));
    });
    return result;
  }
};

DwindleLayout::DwindleLayout() : d(std::make_unique<Impl>()) {}

DwindleLayout::DwindleLayout(const DwindleLayout &other)
    : d(std::make_unique<Impl>()) {
  d->gap = other.d->gap;
  for (const auto &[id, workspace] : other.d->workspaces) {
    auto &copied = d->workspaces[id];
    copied.root = workspace.root ? copy(*workspace.root, nullptr) : nullptr;
    copied.focused = workspace.focused;
    copied.maximized = workspace.maximized;
    copied.minimized = workspace.minimized;
    copied.area = workspace.area;
  }
}

DwindleLayout::~DwindleLayout() = default;

std::unique_ptr<WindowLayout> DwindleLayout::clone() const {
  return std::unique_ptr<WindowLayout>(new DwindleLayout(*this));
}

void DwindleLayout::configure(const Json &settings) {
  d->gap = std::clamp(jsonInt(settings, "gap", d->gap), 0, 64);
}

bool DwindleLayout::insert(LayoutWorkspaceId workspaceId, LayoutWindowId window,
                           Size) {
  if (!window || d->owner(window))
    return false;
  auto &workspace = d->workspaces[workspaceId];
  d->add(workspace, window, nullptr, 0);
  workspace.focused = window;
  return true;
}

bool DwindleLayout::remove(LayoutWindowId window) {
  Workspace *workspace = d->owner(window);
  if (!workspace)
    return false;
  d->take(*workspace, window);
  return true;
}

bool DwindleLayout::setMinimized(LayoutWindowId window, bool minimized) {
  Workspace *workspace = d->owner(window);
  if (!workspace || workspace->minimized.contains(window) == minimized)
    return false;
  if (minimized) {
    workspace->minimized.insert(window);
    if (workspace->focused == window)
      workspace->focused = firstShown(workspace->root.get(), *workspace);
  } else {
    workspace->minimized.erase(window);
  }
  return true;
}

bool DwindleLayout::setMaximized(LayoutWindowId window, bool maximized) {
  Workspace *workspace = d->owner(window);
  if (!workspace)
    return false;
  const LayoutWindowId next =
      maximized ? window
                : (workspace->maximized == window ? 0 : workspace->maximized);
  if (next == workspace->maximized)
    return false;
  workspace->maximized = next;
  return true;
}

bool DwindleLayout::moveToWorkspace(LayoutWindowId window,
                                    LayoutWorkspaceId workspaceId) {
  LayoutWorkspaceId from = 0;
  Workspace *source = d->owner(window, &from);
  if (!source || from == workspaceId)
    return false;
  const bool minimized = source->minimized.contains(window);
  const bool maximized = source->maximized == window;
  d->take(*source, window);
  auto &destination = d->workspaces[workspaceId];
  d->add(destination, window, nullptr, 0);
  if (minimized)
    destination.minimized.insert(window);
  if (maximized)
    destination.maximized = window;
  return true;
}

void DwindleLayout::removeWorkspace(LayoutWorkspaceId removed) {
  decltype(d->workspaces) kept;
  for (auto &[id, workspace] : d->workspaces)
    if (id != removed)
      kept.emplace(id > removed ? id - 1 : id, std::move(workspace));
  d->workspaces = std::move(kept);
}

bool DwindleLayout::focus(LayoutWindowId window) {
  Workspace *workspace = d->owner(window);
  if (!workspace || workspace->minimized.contains(window))
    return false;
  workspace->focused = window;
  return true;
}

bool DwindleLayout::performAction(const std::string &action,
                                  const Json &payload) {
  const auto window =
      static_cast<LayoutWindowId>(jsonInteger(payload, "window"));
  const auto target =
      static_cast<LayoutWindowId>(jsonInteger(payload, "target"));
  const int dx = jsonInt(payload, "dx");
  const int dy = jsonInt(payload, "dy");

  if (action == "focus-direction") {
    const auto found = d->workspaces.find(
        static_cast<LayoutWorkspaceId>(jsonInteger(payload, "workspace")));
    if (found == d->workspaces.end())
      return false;
    auto &workspace = found->second;
    const auto next = neighbour(workspace, workspace.focused, dx, dy);
    if (!next)
      return false;
    workspace.focused = next;
    return true;
  }

  Workspace *workspace = d->owner(window);
  if (!workspace)
    return false;
  Node *leaf = findLeaf(workspace->root.get(), window);

  // Exchanges the places of two windows of the workspace.
  const auto swapWith = [&](LayoutWindowId other) {
    Node *otherLeaf = findLeaf(workspace->root.get(), other);
    if (!otherLeaf || otherLeaf == leaf)
      return false;
    std::swap(leaf->window, otherLeaf->window);
    workspace->focused = window;
    return true;
  };
  // Moves `window` into `target`'s place, splitting it on `edges`' side.
  const auto splitInto = [&](LayoutWindowId into, std::uint32_t edges) {
    if (into == window || !findLeaf(workspace->root.get(), into))
      return false;
    const bool minimized = workspace->minimized.contains(window);
    d->take(*workspace, window);
    d->add(*workspace, window, findLeaf(workspace->root.get(), into), edges);
    if (minimized)
      workspace->minimized.insert(window);
    workspace->focused = window;
    return true;
  };

  if (action == "move-direction")
    return swapWith(neighbour(*workspace, window, dx, dy));
  if (action == "swap")
    return swapWith(target);
  if (action == "split-into") {
    const auto edges = static_cast<std::uint32_t>(jsonInt(payload, "edges"));
    // One side: a half of the target.
    if (edges != kTop && edges != kBottom && edges != kLeft && edges != kRight)
      return false;
    return splitInto(target, edges);
  }
  // The overview's drops: beside the target, or in its column (below it).
  if (action == "insert-beside")
    return splitInto(target, jsonBool(payload, "after", true) ? kBottom : kTop);
  if (action == "insert-column")
    return splitInto(target, jsonBool(payload, "after", true) ? kRight : kLeft);
  if (action == "toggle-split") {
    if (!leaf->parent)
      return false;
    leaf->parent->stacked = !leaf->parent->stacked;
    return true;
  }
  if (action == "split-ratio") {
    // Grows (or shrinks) the window by `percent` of its split.
    Node *split = leaf->parent;
    if (!split)
      return false;
    const double change = jsonInt(payload, "percent") / 100.0;
    const double grow = split->first.get() == leaf ? change : -change;
    split->ratio =
        std::clamp(split->ratio + grow, kMinimumRatio, 1.0 - kMinimumRatio);
    return true;
  }
  if (action == "resize-edges") {
    // The window was `width` by `height` when its edges started moving by
    // (dx, dy): each edge's split takes the window to the size that makes.
    const auto edges = static_cast<std::uint32_t>(jsonInt(payload, "edges"));
    bool changed = false;
    for (const std::uint32_t edge : {kTop, kBottom, kLeft, kRight}) {
      if (!(edges & edge))
        continue;
      Node *split = splitAt(leaf, edge, *workspace);
      if (!split)
        continue;
      const bool horizontal = edge == kLeft || edge == kRight;
      const Node *side =
          inside(leaf, split->first.get()) ? split->first.get() : split->second.get();
      const int start = horizontal ? jsonInt(payload, "width")
                                   : jsonInt(payload, "height");
      const int moved = horizontal ? dx : dy;
      const int wanted = edge == kRight || edge == kBottom ? start + moved
                                                           : start - moved;
      // The window's share of its side stays as it is.
      const int windowLength =
          horizontal ? leaf->rect.width() : leaf->rect.height();
      const int sideLength =
          horizontal ? side->rect.width() : side->rect.height();
      const double share =
          windowLength > 0 && sideLength > 0
              ? static_cast<double>(windowLength) / sideLength
              : 1.0;
      const int length =
          horizontal ? split->rect.width() : split->rect.height();
      const int available = std::max(2, length - d->gap);
      const int minimum = std::min(kMinimumSide, available / 2);
      const int sideWanted = static_cast<int>(std::lround(wanted / share));
      const int head = side == split->first.get() ? sideWanted
                                                  : available - sideWanted;
      split->ratio = static_cast<double>(
                         std::clamp(head, minimum, available - minimum)) /
                     available;
      changed = true;
    }
    return changed;
  }
  return false;
}

std::vector<WindowPlacement> DwindleLayout::layout(LayoutWorkspaceId workspaceId,
                                                   Rect area) {
  auto &workspace = d->workspaces[workspaceId];
  workspace.area = area;
  if (workspace.root)
    place(*workspace.root, area, workspace, d->gap);
  return d->placements(workspaceId, false);
}

std::vector<WindowPlacement>
DwindleLayout::presentation(LayoutWorkspaceId workspaceId, Rect area) {
  layout(workspaceId, area);
  return d->placements(workspaceId, true);
}

WorkspaceLayoutSnapshot DwindleLayout::snapshot(LayoutWorkspaceId workspaceId) const {
  WorkspaceLayoutSnapshot result;
  result.workspace = workspaceId;
  const auto found = d->workspaces.find(workspaceId);
  if (found == d->workspaces.end())
    return result;
  result.focusedWindow = found->second.focused;
  result.maximizedWindow = found->second.maximized;
  result.columns = d->placements(workspaceId, true);
  return result;
}

} // namespace LunaDash
