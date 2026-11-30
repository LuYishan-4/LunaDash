#pragma once

#include <memory>
#include <unordered_map>

struct wlr_scene_buffer;

namespace LunaDash {

// The opacity of clients' scene buffers. wlroots sets it back to its own at
// every commit, and each change works out again what is visible in the scene:
// twice a commit, for every band of a rounded window. Here it stays as set.
class SurfaceOpacity final {
public:
  SurfaceOpacity();
  ~SurfaceOpacity();
  SurfaceOpacity(const SurfaceOpacity &) = delete;
  SurfaceOpacity &operator=(const SurfaceOpacity &) = delete;

  void set(wlr_scene_buffer *buffer, float opacity);

private:
  struct Keeper;
  std::unordered_map<wlr_scene_buffer *, std::unique_ptr<Keeper>> keepers_;
};

} // namespace LunaDash
