#include "compositor/layout/ScrollingLayout.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <utility>

namespace LunaDash {
namespace {

constexpr std::size_t kMaximumColumnMembers = 8;
constexpr double kDefaultWeight = 100.0;
constexpr int kMinimumWidth = 120;
constexpr int kMinimumHeight = 80;

struct Member {
  LayoutWindowId window = 0;
  bool minimized = false;
  double weight = kDefaultWeight;
  Rect geometry;
};

// A place in a column, above or below another window; 0 for none.
struct Place {
  LayoutWindowId target = 0;
  bool after = true;
};

struct Column {
  std::vector<Member> members;
  // Share of the screen width; resizing sets it from pixels.
  double proportion = 0.5;
  // Fills the screen; the other columns keep their place beside it.
  bool maximized = false;
  // Where its window goes back to once it is no longer maximized.
  Place home;
  int x = 0;
  int width = 0;
};

struct Workspace {
  std::vector<Column> columns;
  LayoutWindowId focused = 0;
  // Left edge of the view within the strip of columns.
  int scroll = 0;
  bool centerRequested = false;
  Rect area;
};

struct Location {
  std::size_t column = 0;
  std::size_t member = 0;
  bool found = false;
};

Location find(const Workspace &workspace, LayoutWindowId window) {
  for (std::size_t c = 0; c < workspace.columns.size(); ++c)
    for (std::size_t m = 0; m < workspace.columns[c].members.size(); ++m)
      if (workspace.columns[c].members[m].window == window)
        return {c, m, true};
  return {};
}

bool active(const Column &column) {
  return std::any_of(column.members.begin(), column.members.end(),
                     [](const Member &member) { return !member.minimized; });
}

std::size_t activeCount(const Column &column) {
  return static_cast<std::size_t>(
      std::count_if(column.members.begin(), column.members.end(),
                    [](const Member &member) { return !member.minimized; }));
}

// A maximized column fills the screen while it holds one visible window; a
// window grouped into it later makes it an ordinary column again.
bool fills(const Column &column) {
  return column.maximized && activeCount(column) == 1;
}

// The first visible window of a column, preferring row `row`.
LayoutWindowId memberAt(const Column &column, int row) {
  std::vector<LayoutWindowId> visible;
  for (const auto &member : column.members)
    if (!member.minimized)
      visible.push_back(member.window);
  if (visible.empty())
    return 0;
  return visible[static_cast<std::size_t>(
      std::clamp(row, 0, static_cast<int>(visible.size()) - 1))];
}

int rowOf(const Column &column, LayoutWindowId window) {
  int row = 0;
  for (const auto &member : column.members) {
    if (member.window == window)
      return row;
    if (!member.minimized)
      ++row;
  }
  return 0;
}

// The next column with a visible window to the left (-1) or right (1).
Column *neighbour(Workspace &workspace, std::size_t column, int step) {
  for (auto index = static_cast<std::ptrdiff_t>(column) + step;
       step != 0 && index >= 0 &&
       index < static_cast<std::ptrdiff_t>(workspace.columns.size());
       index += step)
    if (active(workspace.columns[static_cast<std::size_t>(index)]))
      return &workspace.columns[static_cast<std::size_t>(index)];
  return nullptr;
}

// The next visible window above (-1) or below (1) in a column.
Member *rowBeside(Column &column, std::size_t member, int step) {
  for (auto index = static_cast<std::ptrdiff_t>(member) + step;
       step != 0 && index >= 0 &&
       index < static_cast<std::ptrdiff_t>(column.members.size());
       index += step)
    if (!column.members[static_cast<std::size_t>(index)].minimized)
      return &column.members[static_cast<std::size_t>(index)];
  return nullptr;
}

// Takes a window out of its column, into one of its own beside it.
Column &takeOut(Workspace &workspace, const Location &location, bool after) {
  auto &from = workspace.columns[location.column];
  Column column;
  column.proportion = from.proportion;
  column.members.push_back(from.members[location.member]);
  from.members.erase(from.members.begin() +
                     static_cast<std::ptrdiff_t>(location.member));
  return *workspace.columns.insert(
      workspace.columns.begin() +
          static_cast<std::ptrdiff_t>(location.column + (after ? 1 : 0)),
      std::move(column));
}

void eraseEmpty(Workspace &workspace) {
  std::erase_if(workspace.columns,
                [](const Column &column) { return column.members.empty(); });
}

// Moves a window above or below another one, unless that column is full.
bool moveBeside(Workspace &workspace, LayoutWindowId window, Place place) {
  const auto location = find(workspace, window);
  const auto other = find(workspace, place.target);
  if (!location.found || !other.found || window == place.target ||
      (other.column != location.column &&
       workspace.columns[other.column].members.size() >= kMaximumColumnMembers))
    return false;
  auto &members = workspace.columns[location.column].members;
  const Member member = members[location.member];
  members.erase(members.begin() + static_cast<std::ptrdiff_t>(location.member));
  eraseEmpty(workspace);
  const auto destination = find(workspace, place.target);
  auto &rows = workspace.columns[destination.column].members;
  rows.insert(rows.begin() + static_cast<std::ptrdiff_t>(
                                 destination.member + (place.after ? 1 : 0)),
              member);
  return true;
}

// The room for columns: the work area without the gaps at its sides.
int viewportWidth(const Workspace &workspace, int gap) {
  return std::max(1, workspace.area.width() - 2 * gap);
}

// A column and the gap after it share the screen: two at a half fill it.
void setWidth(Column &column, int width, int viewport, int gap) {
  column.maximized = false;
  column.proportion = static_cast<double>(width + gap) / (viewport + gap);
}

// Gives a column the width its side (-1 left, 1 right, 0 neither) is dragged
// to. The column beside that side makes room, so that only the border between
// them moves. Without one, columns that all fit stay centred, so both sides
// move.
bool dragWidth(Workspace &workspace, std::size_t index, int side, int width,
               int change, int gap) {
  auto &column = workspace.columns[index];
  const int viewport = viewportWidth(workspace, gap);
  auto *beside = neighbour(workspace, index, side);
  if (beside && !fills(*beside)) {
    const int total = column.width + beside->width;
    const int least = std::max(kMinimumWidth, total - viewport);
    const int most = std::min(viewport, total - kMinimumWidth);
    if (least > most)
      return false;
    width = std::clamp(width + change, least, most);
    setWidth(*beside, total - width, viewport, gap);
  } else {
    int others = -gap;
    for (const auto &other : workspace.columns)
      if (active(other))
        others += other.width + gap;
    others -= column.width;
    const bool centred = side != 0 && others + width <= viewport;
    const int most = centred ? viewport - others : viewport;
    width = std::clamp(width + (centred ? 2 * change : change),
                       std::min(kMinimumWidth, most), most);
  }
  setWidth(column, width, viewport, gap);
  return true;
}

// Gives a window the height its upper (-1) or lower (1) side is dragged to;
// the window beside that side makes room.
bool dragHeight(Column &column, std::size_t index, int side, int height) {
  auto *beside = rowBeside(column, index, side);
  if (!beside)
    return false;
  auto &member = column.members[index];
  const int total = member.geometry.height() + beside->geometry.height();
  if (total < 2 * kMinimumHeight)
    return false;
  double sum = 0.0;
  for (auto &row : column.members)
    if (!row.minimized)
      sum += row.weight = row.geometry.height();
  member.weight = std::clamp(height, kMinimumHeight, total - kMinimumHeight);
  beside->weight = total - member.weight;
  // A window that joins later, at the default weight, gets an average height.
  const double scale =
      kDefaultWeight * static_cast<double>(activeCount(column)) / sum;
  for (auto &row : column.members)
    if (!row.minimized)
      row.weight *= scale;
  return true;
}

void repairFocus(Workspace &workspace) {
  const auto location = find(workspace, workspace.focused);
  if (location.found &&
      !workspace.columns[location.column].members[location.member].minimized)
    return;
  workspace.focused = 0;
  const std::size_t start = location.found ? location.column : 0;
  for (std::size_t distance = 0; distance < workspace.columns.size();
       ++distance) {
    for (const auto index : {start + distance, start - distance}) {
      if (index >= workspace.columns.size())
        continue;
      if (const auto window = memberAt(workspace.columns[index], 0)) {
        workspace.focused = window;
        return;
      }
    }
  }
}

} // namespace

class ScrollingLayout::Impl {
public:
  std::pair<LayoutWorkspaceId, Workspace *> locate(LayoutWindowId window) {
    for (auto &[id, workspace] : workspaces)
      if (find(workspace, window).found)
        return {id, &workspace};
    return {0, nullptr};
  }

  // A new column right of the focused one.
  void addColumn(Workspace &workspace, Member member) {
    std::size_t index = workspace.columns.size();
    if (const auto location = find(workspace, workspace.focused);
        location.found)
      index = location.column + 1;
    Column column;
    column.proportion = proportion;
    column.members.push_back(member);
    workspace.columns.insert(workspace.columns.begin() +
                                 static_cast<std::ptrdiff_t>(index),
                             std::move(column));
  }

  int gap = 12;
  double proportion = 0.5;
  bool alwaysCenter = false;
  std::unordered_map<LayoutWorkspaceId, Workspace> workspaces;
};

ScrollingLayout::ScrollingLayout() : d(std::make_unique<Impl>()) {}
ScrollingLayout::ScrollingLayout(const ScrollingLayout &other)
    : WindowLayout(other), d(std::make_unique<Impl>(*other.d)) {}
ScrollingLayout::~ScrollingLayout() = default;

std::unique_ptr<WindowLayout> ScrollingLayout::clone() const {
  return std::unique_ptr<WindowLayout>(new ScrollingLayout(*this));
}

void ScrollingLayout::configure(const Json &settings) {
  d->gap = std::clamp(jsonInt(settings, "gap", d->gap), 0, 64);
  d->proportion =
      std::clamp(jsonInt(settings, "columnWidth",
                         static_cast<int>(std::lround(d->proportion * 100))),
                 20, 100) /
      100.0;
  const auto center = jsonString(settings, "centerFocusedColumn");
  if (center == "never" || center == "always")
    d->alwaysCenter = center == "always";
}

bool ScrollingLayout::insert(LayoutWorkspaceId workspaceId,
                             LayoutWindowId window, Size) {
  if (!window || d->locate(window).second)
    return false;
  auto &workspace = d->workspaces[workspaceId];
  d->addColumn(workspace, {window, false, kDefaultWeight, {}});
  workspace.focused = window;
  return true;
}

bool ScrollingLayout::remove(LayoutWindowId window) {
  auto [workspaceId, workspace] = d->locate(window);
  if (!workspace)
    return false;
  const auto location = find(*workspace, window);
  const auto previous = [&] {
    if (workspace->focused != window)
      return LayoutWindowId{0};
    for (std::size_t column = location.column + 1; column > 0;) {
      --column;
      std::size_t member = column == location.column
                               ? location.member
                               : workspace->columns[column].members.size();
      while (member > 0) {
        const auto &candidate = workspace->columns[column].members[--member];
        if (!candidate.minimized)
          return candidate.window;
      }
    }
    return LayoutWindowId{0};
  }();
  auto &members = workspace->columns[location.column].members;
  members.erase(members.begin() +
                static_cast<std::ptrdiff_t>(location.member));
  if (workspace->focused == window)
    workspace->focused = previous;
  eraseEmpty(*workspace);
  repairFocus(*workspace);
  if (workspace->columns.empty())
    d->workspaces.erase(workspaceId);
  return true;
}

bool ScrollingLayout::setMinimized(LayoutWindowId window, bool minimized) {
  auto [workspaceId, workspace] = d->locate(window);
  (void)workspaceId;
  if (!workspace)
    return false;
  const auto location = find(*workspace, window);
  auto &member = workspace->columns[location.column].members[location.member];
  if (member.minimized == minimized)
    return true;
  member.minimized = minimized;
  if (!minimized)
    workspace->focused = window;
  repairFocus(*workspace);
  return true;
}

bool ScrollingLayout::setMaximized(LayoutWindowId window, bool maximized) {
  auto [workspaceId, workspace] = d->locate(window);
  (void)workspaceId;
  if (!workspace)
    return false;
  const auto location = find(*workspace, window);
  auto *column = &workspace->columns[location.column];
  if (column->maximized == maximized)
    return true;
  if (!maximized) {
    column->maximized = false;
    const auto home = std::exchange(column->home, {});
    if (column->members.size() == 1)
      moveBeside(*workspace, window, home);
    return true;
  }
  // A window sharing a column leaves it while it is maximized: the maximized
  // column holds it alone.
  Place home;
  if (column->members.size() > 1) {
    const bool after = location.member > 0;
    home = {column->members[after ? location.member - 1 : 1].window, after};
    column = &takeOut(*workspace, location, true);
  }
  column->home = home;
  column->maximized = true;
  workspace->focused = window;
  return true;
}

bool ScrollingLayout::moveToWorkspace(LayoutWindowId window,
                                      LayoutWorkspaceId destinationId) {
  auto [sourceId, source] = d->locate(window);
  if (!source)
    return false;
  if (sourceId == destinationId)
    return true;
  const auto location = find(*source, window);
  auto &members = source->columns[location.column].members;
  const Member member = members[location.member];
  const bool maximized = source->columns[location.column].maximized;
  members.erase(members.begin() +
                static_cast<std::ptrdiff_t>(location.member));
  eraseEmpty(*source);
  repairFocus(*source);
  if (source->columns.empty())
    d->workspaces.erase(sourceId);
  auto &destination = d->workspaces[destinationId];
  if (maximized)
    for (auto &column : destination.columns)
      column.maximized = false;
  d->addColumn(destination, member);
  if (const auto added = find(destination, window); added.found)
    destination.columns[added.column].maximized = maximized;
  if (!member.minimized)
    destination.focused = window;
  repairFocus(destination);
  return true;
}

void ScrollingLayout::removeWorkspace(LayoutWorkspaceId removed) {
  decltype(d->workspaces) kept;
  for (auto &[id, workspace] : d->workspaces)
    if (id != removed)
      kept.emplace(id > removed ? id - 1 : id, std::move(workspace));
  d->workspaces = std::move(kept);
}

bool ScrollingLayout::focus(LayoutWindowId window) {
  auto [workspaceId, workspace] = d->locate(window);
  (void)workspaceId;
  if (!workspace)
    return false;
  const auto location = find(*workspace, window);
  if (workspace->columns[location.column].members[location.member].minimized)
    return false;
  workspace->focused = window;
  return true;
}

bool ScrollingLayout::performAction(const std::string &action,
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
    const auto location = find(workspace, workspace.focused);
    if (!location.found)
      return false;
    const auto &current = workspace.columns[location.column];
    const int row = rowOf(current, workspace.focused);
    if (dy != 0) {
      const auto next = memberAt(current, row + dy);
      if (!next || next == workspace.focused)
        return false;
      workspace.focused = next;
      return true;
    }
    const auto *beside = neighbour(workspace, location.column, dx);
    if (!beside)
      return false;
    workspace.focused = memberAt(*beside, row);
    return true;
  }

  auto [workspaceId, workspace] = d->locate(window);
  (void)workspaceId;
  if (!workspace)
    return false;
  auto location = find(*workspace, window);

  if (action == "reorder") {
    // Moves the whole column.
    auto *other =
        neighbour(*workspace, location.column, jsonInt(payload, "direction"));
    if (!other)
      return false;
    std::swap(workspace->columns[location.column], *other);
    workspace->focused = window;
    return true;
  }
  if (action == "swap") {
    const auto other = find(*workspace, target);
    if (!other.found || window == target)
      return false;
    std::swap(workspace->columns[location.column]
                  .members[location.member]
                  .window,
              workspace->columns[other.column].members[other.member].window);
    workspace->focused = window;
    return true;
  }
  if (action == "group-direction") {
    auto &members = workspace->columns[location.column].members;
    if (dy != 0) {
      // Moves the window up or down inside its column.
      const auto other = static_cast<std::ptrdiff_t>(location.member) + dy;
      if (other < 0 || other >= static_cast<std::ptrdiff_t>(members.size()))
        return false;
      std::swap(members[location.member],
                members[static_cast<std::size_t>(other)]);
      workspace->focused = window;
      return true;
    }
    // Out of a column it shares to that side, or else into the next column.
    if (activeCount(workspace->columns[location.column]) > 1) {
      takeOut(*workspace, location, dx > 0);
    } else {
      const auto *beside = neighbour(*workspace, location.column, dx);
      if (!beside ||
          !moveBeside(*workspace, window, {beside->members.back().window, true}))
        return false;
    }
    workspace->focused = window;
    return true;
  }
  if (action == "group-with" || action == "insert-beside") {
    const bool after =
        action == "group-with" || jsonBool(payload, "after", true);
    if (!moveBeside(*workspace, window, {target, after}))
      return false;
    workspace->focused = window;
    return true;
  }
  if (action == "insert-column") {
    if (!find(*workspace, target).found || window == target)
      return false;
    auto &members = workspace->columns[location.column].members;
    Column column;
    column.proportion = workspace->columns[location.column].proportion;
    column.maximized =
        members.size() == 1 && workspace->columns[location.column].maximized;
    column.members.push_back(members[location.member]);
    members.erase(members.begin() +
                  static_cast<std::ptrdiff_t>(location.member));
    eraseEmpty(*workspace);
    const auto beside = find(*workspace, target).column +
                        (jsonBool(payload, "after", true) ? 1 : 0);
    workspace->columns.insert(workspace->columns.begin() +
                                  static_cast<std::ptrdiff_t>(beside),
                              std::move(column));
    workspace->focused = window;
    return true;
  }
  if (action == "expel") {
    if (workspace->columns[location.column].members.size() < 2)
      return false;
    takeOut(*workspace, location, true);
    workspace->focused = window;
    return true;
  }
  if (action == "resize-width") {
    workspace->focused = window;
    return dragWidth(*workspace, location.column, 0, jsonInt(payload, "width"),
                     0, d->gap);
  }
  if (action == "resize-height") {
    auto &column = workspace->columns[location.column];
    const int height = jsonInt(payload, "height");
    return dragHeight(column, location.member, 1, height) ||
           dragHeight(column, location.member, -1, height);
  }
  if (action == "resize-edges") {
    const int edges = jsonInt(payload, "edges");
    const int side = edges & 8 ? 1 : edges & 4 ? -1 : 0;
    const int row = edges & 2 ? 1 : edges & 1 ? -1 : 0;
    auto &column = workspace->columns[location.column];
    const bool wider =
        side && dragWidth(*workspace, location.column, side,
                          jsonInt(payload, "width"), side * dx, d->gap);
    const bool taller = row && dragHeight(column, location.member, row,
                                          jsonInt(payload, "height") + row * dy);
    return wider || taller;
  }
  if (action == "center") {
    workspace->focused = window;
    workspace->centerRequested = true;
    return true;
  }
  return false;
}

std::vector<WindowPlacement> ScrollingLayout::layout(LayoutWorkspaceId workspaceId,
                                                     Rect area) {
  const auto found = d->workspaces.find(workspaceId);
  if (found == d->workspaces.end() || !area.isValid())
    return {};
  auto &workspace = found->second;
  workspace.area = area;
  const int gap = d->gap;
  const int height = std::max(1, area.height() - 2 * gap);
  const int viewport = viewportWidth(workspace, gap);

  // Columns on one horizontal strip, in strip coordinates.
  int x = 0;
  std::vector<Column *> visible;
  for (auto &column : workspace.columns) {
    for (auto &member : column.members)
      member.geometry = {};
    if (!active(column))
      continue;
    // A maximized column takes the work area plus a gap on either side of
    // the strip, so in view its neighbours sit a gap beyond the screen edges.
    column.width =
        fills(column)
            ? area.width() + 2 * gap
            : std::clamp(static_cast<int>(std::lround(
                             column.proportion * (viewport + gap))) -
                             gap,
                         1, viewport);
    column.x = x;
    x += column.width + gap;
    visible.push_back(&column);
  }
  const int strip = std::max(0, x - gap);

  // Scroll so the focused column is on screen; a strip that fits is centred.
  int offset = 0;
  if (strip <= viewport) {
    offset = -(viewport - strip) / 2;
  } else {
    const auto location = find(workspace, workspace.focused);
    const Column *focused =
        location.found ? &workspace.columns[location.column] : nullptr;
    int scroll = workspace.scroll;
    if (focused && active(*focused)) {
      if (fills(*focused))
        scroll = focused->x + 2 * gap;
      else if (d->alwaysCenter || workspace.centerRequested)
        scroll = focused->x + focused->width / 2 - viewport / 2;
      else if (focused->x < scroll)
        scroll = focused->x;
      else if (focused->x + focused->width > scroll + viewport)
        scroll = focused->x + focused->width - viewport;
    }
    workspace.scroll = std::clamp(scroll, 0, strip - viewport);
    offset = workspace.scroll;
  }
  workspace.centerRequested = false;

  for (auto *column : visible) {
    double total = 0.0;
    std::size_t count = 0;
    for (const auto &member : column->members)
      if (!member.minimized) {
        total += member.weight;
        ++count;
      }
    const int available =
        std::max(1, height - gap * static_cast<int>(count - 1));
    int y = area.y() + gap;
    std::size_t index = 0;
    int used = 0;
    for (auto &member : column->members) {
      if (member.minimized)
        continue;
      ++index;
      const int rowHeight =
          index == count ? available - used
                         : static_cast<int>(std::lround(
                               available * member.weight / total));
      member.geometry = Rect(area.x() + gap + column->x - offset, y,
                             column->width, std::max(1, rowHeight));
      // Scrolled into view, a maximized window covers the work area exactly.
      if (fills(*column))
        member.geometry = Rect(area.x() + 2 * gap + column->x - offset,
                               area.y(), area.width(), area.height());
      y += rowHeight + gap;
      used += rowHeight;
    }
  }

  const auto placements =
      filterPlacements(workspaceId, area, snapshot(workspaceId).columns);
  for (auto &column : workspace.columns)
    for (auto &member : column.members)
      for (const auto &placement : placements)
        if (placement.window == member.window)
          member.geometry = placement.geometry;
  return snapshot(workspaceId).columns;
}

std::vector<WindowPlacement>
ScrollingLayout::presentation(LayoutWorkspaceId workspaceId, Rect area) {
  return layout(workspaceId, area);
}

WorkspaceLayoutSnapshot
ScrollingLayout::snapshot(LayoutWorkspaceId workspaceId) const {
  WorkspaceLayoutSnapshot result;
  result.workspace = workspaceId;
  const auto found = d->workspaces.find(workspaceId);
  if (found == d->workspaces.end())
    return result;
  const auto &workspace = found->second;
  result.focusedWindow = workspace.focused;
  for (std::size_t c = 0; c < workspace.columns.size(); ++c) {
    const auto &column = workspace.columns[c];
    Json members = Json::array();
    for (const auto &member : column.members)
      members.push_back(static_cast<std::int64_t>(member.window));
    const int rows = static_cast<int>(activeCount(column));
    int row = 0;
    for (const auto &member : column.members) {
      // xdg edges the pointer can drag: the sides, and those between rows.
      int resizeEdges = 0;
      if (!member.minimized && !fills(column))
        resizeEdges = (row > 0 ? 1 : 0) | (row + 1 < rows ? 2 : 0) | 4 | 8;
      WindowPlacement placement;
      placement.window = member.window;
      placement.width = column.width;
      placement.minimized = member.minimized;
      placement.focused = member.window == workspace.focused;
      placement.maximized = fills(column) && !member.minimized;
      placement.geometry = member.geometry;
      placement.metadata = {{"group", static_cast<int>(c)},
                            {"row", member.minimized ? -1 : row++},
                            {"members", members},
                            {"resizeEdges", resizeEdges}};
      result.columns.push_back(placement);
    }
  }
  return result;
}

} // namespace LunaDash
