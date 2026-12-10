#pragma once

#include "compositor/window/animation/SceneAnimation.hpp"
#include "core/geometry/Geometry.hpp"

#include <krakenwx/scene/Node.hpp>

#include <cstdint>
#include <memory>
#include <vector>


namespace LunaDash {

// The last picture of a shell that went away, kept where it was while the
// shell starts again. It takes no input, and fades out once finished.
class ShellHold final {
public:
  // `area` stays free of windows meanwhile, as the shell's panels kept it.
  explicit ShellHold(const Rect &area) : area_(area) {}
  ShellHold(const ShellHold &) = delete;
  ShellHold &operator=(const ShellHold &) = delete;

  // Copies what `surface` shows now, just above it.
  void keep(kwx::scene::Tree &surface);
  bool empty() const { return copies_.empty(); }
  const Rect &area() const { return area_; }

  void finish() { finished_ = true; }
  bool fading() const { return finished_; }
  // Steps the fade to `nowNs`; false once it is gone.
  bool advance(std::uint64_t nowNs);

private:
  Rect area_;
  std::vector<std::unique_ptr<kwx::scene::Snapshot>> copies_;
  bool finished_ = false;
  std::uint64_t lastNs_ = 0;
  double opacity_ = 1.0;
  double velocity_ = 0.0;
};

} // namespace LunaDash
