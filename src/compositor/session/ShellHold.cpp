#include "compositor/session/ShellHold.hpp"

#include "compositor/wayland/wlroots/WlrootsHeaders.hpp"
#include "compositor/window/WindowTuning.hpp"

#include <algorithm>
#include <cmath>

namespace LunaDash {

ShellHold::~ShellHold() {
  for (auto *tree : trees_)
    wlr_scene_node_destroy(&tree->node);
}

void ShellHold::keep(wlr_scene_tree *layer, wlr_scene_tree *surface) {
  auto *tree = wlr_scene_tree_create(layer);
  if (!tree)
    return;
  trees_.push_back(tree);
  wlr_scene_node_place_above(&tree->node, &surface->node);
  wlr_scene_node_set_position(&tree->node, surface->node.x, surface->node.y);
  wlr_scene_node *child = nullptr;
  wl_list_for_each(child, &surface->children, link) copy(tree, child, 0, 0);
}

void ShellHold::copy(wlr_scene_tree *tree, wlr_scene_node *node, int x, int y) {
  if (!node->enabled)
    return;
  x += node->x;
  y += node->y;
  if (node->type == WLR_SCENE_NODE_TREE) {
    wlr_scene_node *child = nullptr;
    wl_list_for_each(child, &wlr_scene_tree_from_node(node)->children, link)
        copy(tree, child, x, y);
    return;
  }
  if (node->type != WLR_SCENE_NODE_BUFFER)
    return;
  auto *from = wlr_scene_buffer_from_node(node);
  auto *to = from->buffer ? wlr_scene_buffer_create(tree, from->buffer) : nullptr;
  if (!to)
    return;
  to->point_accepts_input = [](wlr_scene_buffer *, double *, double *) {
    return false;
  };
  wlr_scene_buffer_set_source_box(to, &from->src_box);
  wlr_scene_buffer_set_dest_size(to, from->dst_width, from->dst_height);
  wlr_scene_buffer_set_transform(to, from->transform);
  wlr_scene_buffer_set_opacity(to, from->opacity);
  wlr_scene_node_set_position(&to->node, x, y);
  buffers_.emplace_back(to, from->opacity);
}

bool ShellHold::advance(std::uint64_t nowNs) {
  const double seconds =
      lastNs_ && nowNs > lastNs_
          ? std::min(0.1, static_cast<double>(nowNs - lastNs_) / 1e9)
          : 0.0;
  lastNs_ = nowNs;
  if (!finished_)
    return true;
  const auto &spring = WindowTuning::splashFadeSpring;
  stepSceneSpring(opacity_, velocity_, spring, seconds);
  if (opacity_ < spring.restDistance && std::abs(velocity_) < spring.restSpeed)
    return false;
  for (const auto &[buffer, opacity] : buffers_)
    wlr_scene_buffer_set_opacity(
        buffer, opacity * static_cast<float>(std::clamp(opacity_, 0.0, 1.0)));
  return true;
}

} // namespace LunaDash
