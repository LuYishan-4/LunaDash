#include "compositor/renderer/blur/SurfaceOpacity.hpp"
#include "compositor/wayland/wlroots/WlrootsHeaders.hpp"
#include "core/templates/LunaClint.hpp"

#include <functional>
#include <utility>

namespace LunaDash {

#if WLR_VERSION_MINOR >= 19
namespace {

// What wlroots sets on a scene buffer at a commit, apart from its opacity and
// the buffer itself: a change here updates the scene.
struct Shape {
  bool mapped = false;
  int bufferWidth = 0, bufferHeight = 0;
  int width = 0, height = 0;
  wlr_fbox source{};
  wl_output_transform transform = WL_OUTPUT_TRANSFORM_NORMAL;
#if WLR_VERSION_MINOR >= 20
  wlr_color_transfer_function transferFunction{};
  wlr_color_named_primaries primaries{};
  wlr_color_encoding encoding{};
  wlr_color_range range{};
#endif

  explicit Shape(const wlr_scene_buffer &buffer)
      : mapped(buffer.buffer || buffer.WLR_PRIVATE.texture),
        bufferWidth(buffer.WLR_PRIVATE.buffer_width),
        bufferHeight(buffer.WLR_PRIVATE.buffer_height),
        width(buffer.dst_width), height(buffer.dst_height),
        source(buffer.src_box), transform(buffer.transform)
#if WLR_VERSION_MINOR >= 20
        ,
        transferFunction(buffer.transfer_function), primaries(buffer.primaries),
        encoding(buffer.color_encoding), range(buffer.color_range)
#endif
  {
  }

  bool operator==(const Shape &other) const {
    return mapped == other.mapped && bufferWidth == other.bufferWidth &&
           bufferHeight == other.bufferHeight && width == other.width &&
           height == other.height &&
           wlr_fbox_equal(&source, &other.source) &&
           transform == other.transform
#if WLR_VERSION_MINOR >= 20
           && transferFunction == other.transferFunction &&
           primaries == other.primaries && encoding == other.encoding &&
           range == other.range
#endif
        ;
  }
};

} // namespace

// Runs right before and right after wlroots' own commit handler for the
// buffer, so nothing else sees the opacity in between.
struct SurfaceOpacity::Keeper : Templates::LunaClint<Keeper> {
  Keeper(wlr_scene_buffer *node, wlr_scene_surface *scene,
         std::function<void()> remove)
      : buffer(node), destroyed(std::move(remove)), shape(*node) {
    pixman_region32_init(&opaque);
    auto *commit = &scene->surface->events.commit;
    auto *handler = &scene->WLR_PRIVATE.surface_commit.link;
    listen<&Keeper::onBefore, &Keeper::before>(commit);
    listen<&Keeper::onAfter, &Keeper::after>(commit);
    place(before, handler->prev);
    place(after, handler);
    listen<&Keeper::onDestroy, &Keeper::destroy>(&node->node.events.destroy);
  }
  ~Keeper() {
    Templates::detachListeners(before, after, destroy);
    pixman_region32_fini(&opaque);
  }

  static void place(Templates::WaylandSlot &slot, wl_list *behind) {
    wl_list_remove(&slot.listener.link);
    wl_list_insert(behind, &slot.listener.link);
  }

  void onBefore() {
    opacity = buffer->opacity;
    if (opacity == 1.0f)
      return;
    shape = Shape(*buffer);
    pixman_region32_copy(&opaque, &buffer->opaque_region);
    buffer->opacity = 1.0f;
  }
  void onAfter() {
    if (opacity == 1.0f)
      return;
    // As it was, the scene is still right. Otherwise it was updated as if the
    // buffer were opaque, hiding what is below it.
    if (buffer->opacity == 1.0f && shape == Shape(*buffer) &&
        pixman_region32_equal(&opaque, &buffer->opaque_region))
      buffer->opacity = opacity;
    else
      wlr_scene_buffer_set_opacity(buffer, opacity);
  }
  void onDestroy() {
    auto remove = std::move(destroyed); // it deletes this keeper
    remove();
  }

  wlr_scene_buffer *buffer;
  std::function<void()> destroyed;
  float opacity = 1.0f;
  Shape shape;
  pixman_region32_t opaque{};
  Templates::WaylandSlot before;
  Templates::WaylandSlot after;
  Templates::WaylandSlot destroy;
};

void SurfaceOpacity::set(wlr_scene_buffer *buffer, float opacity) {
  if (buffer->opacity == opacity)
    return;
  wlr_scene_buffer_set_opacity(buffer, opacity);
  auto *scene = wlr_scene_surface_try_from_buffer(buffer);
  if (!scene || keepers_.contains(buffer))
    return;
  keepers_.emplace(buffer, std::make_unique<Keeper>(
                               buffer, scene,
                               [this, buffer] { keepers_.erase(buffer); }));
}
#else
struct SurfaceOpacity::Keeper {};

void SurfaceOpacity::set(wlr_scene_buffer *buffer, float opacity) {
  if (buffer->opacity != opacity)
    wlr_scene_buffer_set_opacity(buffer, opacity);
}
#endif

SurfaceOpacity::SurfaceOpacity() = default;
SurfaceOpacity::~SurfaceOpacity() = default;

} // namespace LunaDash
