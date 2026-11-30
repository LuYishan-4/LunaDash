#pragma once

#include "core/geometry/Geometry.hpp"

#include <optional>
#include <vector>

namespace LunaDash {

// Where a window dragged in the overview lands: beside `target` (0 when the
// workspace is empty), as a column of its own or in the target's column.
struct OverviewDrop {
  int workspace = 0;
  int target = 0;
  bool column = true;
  bool after = true;
};

struct OverviewTile {
  int window = 0;
  int column = 0;
  bool fullscreen = false;
  Rect rect;
};

// The tiles of one workspace, column by column, where the overview shows them.
struct OverviewTiles {
  // A fullscreen window's tile is wider than its column; `weight` is how far
  // the neighbours move aside for it.
  struct Spread {
    Rect column;
    Rect tile;
    double weight = 1.0;
  };
  std::vector<OverviewTile> tiles;
  std::vector<Spread> spreads;

  const OverviewTile *find(int window) const;
  int left() const;
  void translate(int dx);
  // Neighbours keep their distance to the column's edge, now the tile's.
  Rect movedAside(Rect rect) const;
};

double tileCenter(const OverviewTile &tile);

// Where `window` is now, as a drop that would leave it there.
OverviewDrop dropInPlace(const OverviewTiles &tiles, int window, int workspace);
// The drop nearest `center`, the middle of the dragged `window`: on the side
// of a column, or in it near the top or bottom of a tile when `stack` allows.
OverviewDrop dropNearest(const OverviewTiles &tiles, int window, PointF center,
                         int workspace, bool stack);
// `drop` moved past `steps` columns (negative to the left), or nothing at the
// end.
std::optional<OverviewDrop> dropAlong(const OverviewTiles &tiles, int window,
                                      const OverviewDrop &drop, int steps);
// Among the tiles without the dragged window, the middle of the column the
// drop makes or joins.
double dropCenter(const OverviewTiles &tiles, const OverviewDrop &drop, int gap);

} // namespace LunaDash
