#pragma once

#include "compositor/window/animation/SceneAnimation.hpp"
#include "core/geometry/Geometry.hpp"

#include <cstdint>
#include <utility>
#include <vector>

struct wlr_scene_buffer;
struct wlr_scene_node;
struct wlr_scene_tree;

namespace LunaDash {

// The last picture of a shell that went away, kept where it was while the
// shell starts again. It takes no input, and fades out once finished.
class ShellHold final {
public:
  // `area` stays free of windows meanwhile, as the shell's panels kept it.
  explicit ShellHold(const Rect &area) : area_(area) {}
  ~ShellHold();
  ShellHold(const ShellHold &) = delete;
  ShellHold &operator=(const ShellHold &) = delete;

  // Copies what `surface`, in `layer`, shows now.
  void keep(wlr_scene_tree *layer, wlr_scene_tree *surface);
  bool empty() const { return trees_.empty(); }
  const Rect &area() const { return area_; }

  void finish() { finished_ = true; }
  bool fading() const { return finished_; }
  // Steps the fade to `nowNs`; false once it is gone.
  bool advance(std::uint64_t nowNs);

private:
  void copy(wlr_scene_tree *tree, wlr_scene_node *node, int x, int y);

  Rect area_;
  std::vector<wlr_scene_tree *> trees_;
  // Each with the opacity it had.
  std::vector<std::pair<wlr_scene_buffer *, float>> buffers_;
  bool finished_ = false;
  std::uint64_t lastNs_ = 0;
  double opacity_ = 1.0;
  double velocity_ = 0.0;
};

} // namespace LunaDash
