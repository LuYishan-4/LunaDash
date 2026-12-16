#include "compositor/layout/DwindleLayout.hpp"
#include "compositor/window/WindowTemplate.hpp"

namespace LunaDash {
namespace {
std::unique_ptr<WindowLayout> createDwindleLayout() {
  return std::make_unique<DwindleLayout>();
}


Json defaultWindowAnimation() {
  return {{"duration", -1},
          {"enterOffset", 8},
          {"focusOpacity", 1.0},
          {"exitScale", 0.96},
          {"easing", "outCubic"}};
}

// Critically damped springs: no overshoot, and interrupted motions continue
// with their velocity. windowMovement is every displacement: layout moves and
// resizes and workspace switches share it. windowMaximize, softer, takes a
// window to or from maximized and fullscreen (about 0.4 s instead of 0.25 s).
Json defaultWindowMotion() {
  const auto spring = [](double stiffness) {
    return Json{{"stiffness", stiffness}, {"dampingRatio", 1.0}};
  };
  return {{"openScale", 0.92},
          {"closeDuration", 150},
          {"windowOpen", spring(800)},
          {"windowMovement", spring(800)},
          {"windowMaximize", spring(310)}};
}

Json tilingActions() {
  const auto window = windowLayoutIntegerParameter(1, 2147483647, 1);
  const auto workspace = windowLayoutIntegerParameter(0, 2147483647);
  const auto step = windowLayoutIntegerParameter(-1, 1);
  const auto after = Json::object({{"type", "boolean"}, {"default", true}});
  // xdg edges: top 1, bottom 2, left 4, right 8.
  const auto edges = windowLayoutIntegerParameter(1, 15, 1);
  const auto moved = windowLayoutIntegerParameter(-32768, 32768);
  const auto size = windowLayoutIntegerParameter(1, 32768, 1);
  return {
      {"focus-direction", windowLayoutAction("Directional focus",
          {{"workspace", workspace}, {"dx", step}, {"dy", step}}, false, true)},
      {"move-direction", windowLayoutAction("Move window",
          {{"window", window}, {"workspace", workspace}, {"dx", step}, {"dy", step}},
          false, true)},
      {"swap", windowLayoutAction("Swap windows", {{"window", window}, {"target", window}})},
      // Into the target's place, splitting it on one side.
      {"split-into", windowLayoutAction("Split a window",
          {{"window", window}, {"target", window}, {"edges", edges}})},
      {"insert-beside", windowLayoutAction("Insert below or above a window",
          {{"window", window}, {"target", window}, {"after", after}})},
      {"insert-column", windowLayoutAction("Insert beside a window",
          {{"window", window}, {"target", window}, {"after", after}})},
      {"toggle-split", windowLayoutAction("Toggle the split direction", {{"window", window}})},
      {"split-ratio", windowLayoutAction("Resize within the split",
          {{"window", window}, {"percent", windowLayoutIntegerParameter(-90, 90)}})},
      // xdg edges dragged by (dx, dy) since the window was this size.
      {"resize-edges", windowLayoutAction("Resize from its edges",
          {{"window", window}, {"edges", edges}, {"width", size}, {"height", size},
           {"dx", moved}, {"dy", moved}})}};
}

// Tiling: windows split the screen between them (dwindle). A new window
// splits the focused one along its longer side; a closed one's place goes back
// to its neighbour. `gap` is between windows, `outerGap` around them.
WindowTemplate tilingTemplate() {
  static const Json schema{
      {"gap", Json::object({{"type", "integer"},
                           {"default", 12},
                           {"minimum", 0},
                           {"maximum", 64},
                           {"label", "Gaps between windows"}})},
      {"outerGap", Json::object({{"type", "integer"},
                                {"default", 12},
                                {"minimum", 0},
                                {"maximum", 64},
                                {"label", "Gaps at the screen edges"}})}};
  static const auto actions = tilingActions();
  WindowTemplate value{"tiling", &createDwindleLayout, schema,
                       windowTemplateDefaults(schema), actions,
                       defaultWindowAnimation()};
  value.layoutMode = "tiling";
  value.sharesDesktopGap = true;
  value.motion = defaultWindowMotion();
  return value;
}
} // namespace


void registerBuiltinWindowTemplates() {
  registerWindowTemplate(tilingTemplate(), true);
}

} // namespace LunaDash
