#include "compositor/window/OverviewTiles.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

namespace LunaDash {
namespace {

struct Column {
  int index = 0;
  int window = 0;
  double left = 0.0;
  double right = 0.0;
};

std::vector<Column> columnsOf(const OverviewTiles &tiles, int except = 0) {
  std::vector<Column> columns;
  for (const auto &tile : tiles.tiles)
    if (tile.window != except &&
        (columns.empty() || columns.back().index != tile.column))
      columns.push_back({tile.column, tile.window,
                         static_cast<double>(tile.rect.x()),
                         static_cast<double>(tile.rect.x() + tile.rect.width())});
  return columns;
}

} // namespace

const OverviewTile *OverviewTiles::find(int window) const {
  const auto found = std::ranges::find(tiles, window, &OverviewTile::window);
  return found == tiles.end() ? nullptr : &*found;
}

int OverviewTiles::left() const {
  return tiles.empty() ? 0 : tiles.front().rect.x();
}

void OverviewTiles::translate(int dx) {
  for (auto &tile : tiles)
    tile.rect.translate(dx, 0);
  for (auto &spread : spreads) {
    spread.column.translate(dx, 0);
    spread.tile.translate(dx, 0);
  }
}

Rect OverviewTiles::movedAside(Rect rect) const {
  const int center = rect.center().x();
  for (const auto &spread : spreads) {
    const int shift = center < spread.column.center().x()
                          ? spread.tile.x() - spread.column.x()
                          : spread.tile.x() + spread.tile.width() -
                                (spread.column.x() + spread.column.width());
    rect.translate(static_cast<int>(std::lround(shift * spread.weight)), 0);
  }
  return rect;
}

double tileCenter(const OverviewTile &tile) {
  return tile.rect.x() + tile.rect.width() / 2.0;
}

OverviewDrop dropInPlace(const OverviewTiles &tiles, int window, int workspace) {
  const auto *tile = tiles.find(window);
  if (!tile)
    return {workspace};
  const auto index = static_cast<std::size_t>(tile - tiles.tiles.data());
  const auto *previous = index > 0 ? tile - 1 : nullptr;
  const auto *next = index + 1 < tiles.tiles.size() ? tile + 1 : nullptr;
  if (previous && previous->column == tile->column)
    return {workspace, previous->window, false, true};
  if (next && next->column == tile->column)
    return {workspace, next->window, false, false};
  if (previous)
    return {workspace, previous->window, true, true};
  if (next)
    return {workspace, next->window, true, false};
  return {workspace};
}

OverviewDrop dropNearest(const OverviewTiles &tiles, int window, PointF center,
                         int workspace, bool stack) {
  OverviewDrop drop{workspace};
  double nearest = std::numeric_limits<double>::infinity();
  const auto consider = [&](double distance, const OverviewDrop &candidate) {
    if (distance >= nearest)
      return;
    nearest = distance;
    drop = candidate;
  };
  for (const auto &column : columnsOf(tiles, window)) {
    consider(std::abs(center.x() - column.left),
             {workspace, column.window, true, false});
    consider(std::abs(center.x() - column.right),
             {workspace, column.window, true, true});
  }
  if (!stack)
    return drop;
  for (const auto &tile : tiles.tiles) {
    const Rect &rect = tile.rect;
    if (tile.window == window || tile.fullscreen || center.x() < rect.x() ||
        center.x() >= rect.x() + rect.width())
      continue;
    const double reach = rect.height() / 4.0;
    const double top = std::abs(center.y() - rect.y());
    const double bottom = std::abs(center.y() - (rect.y() + rect.height()));
    if (top < reach)
      consider(top, {workspace, tile.window, false, false});
    if (bottom < reach)
      consider(bottom, {workspace, tile.window, false, true});
  }
  return drop;
}

std::optional<OverviewDrop> dropAlong(const OverviewTiles &tiles, int window,
                                      const OverviewDrop &drop, int steps) {
  const auto *target = tiles.find(drop.target);
  if (!target)
    return std::nullopt;
  const auto columns = columnsOf(tiles, window);
  const int index = static_cast<int>(
      std::ranges::find(columns, target->column, &Column::index) -
      columns.begin());
  // How many columns come before it. Out of a column, the first step only
  // leaves it.
  const int from = index + ((drop.column ? drop.after : steps < 0) ? 1 : 0);
  const int to = std::clamp(from + steps, 0, static_cast<int>(columns.size()));
  if (to == from)
    return std::nullopt;
  const bool after = to > 0;
  return OverviewDrop{
      drop.workspace,
      columns[static_cast<std::size_t>(after ? to - 1 : 0)].window, true, after};
}

double dropCenter(const OverviewTiles &tiles, const OverviewDrop &drop, int gap) {
  const auto *target = tiles.find(drop.target);
  if (!target)
    return 0.0;
  if (!drop.column)
    return tileCenter(*target);
  const auto columns = columnsOf(tiles);
  const auto index = static_cast<std::size_t>(
      std::ranges::find(columns, target->column, &Column::index) -
      columns.begin());
  if (drop.after)
    return index + 1 < columns.size()
               ? (columns[index].right + columns[index + 1].left) / 2.0
               : columns[index].right + gap / 2.0;
  return index > 0 ? (columns[index - 1].right + columns[index].left) / 2.0
                   : columns[index].left - gap / 2.0;
}

} // namespace LunaDash
