#pragma once

#include "compositor/window/animation/SceneAnimation.hpp"
#include "core/geometry/Geometry.hpp"

namespace LunaDash::WindowTuning {


inline constexpr int workspaceSlideGap = 48;

inline constexpr Size defaultFloatingSize{720, 500};
// Floating windows that would open on the same spot step this far apart.
inline constexpr int cascadeStep = 32;

inline constexpr int minimizeDropMinimum = 48;
inline constexpr int minimizeDropDivisor = 6;
// The invisible border that resizes a window, outside a floating one or
// across the gap between tiles (and into them when the gap is narrower), how
// far a corner reaches along the edges, and the smallest size a resize leaves.
inline constexpr int resizeBorder = 10;
inline constexpr int resizeCorner = 24;
inline constexpr Size minimumWindowSize{120, 80};

// The workspace overview: workspaces shrink to this scale, stacked with this gap
// (in screen pixels before scaling), zooming on this spring (in units of the zoom).
inline constexpr double overviewZoom = 0.5;
inline constexpr int overviewWorkspaceGap = 96;
inline constexpr SceneSpring overviewSpring{800.0, 0.92, 0.001, 0.01};
// Sliding between workspaces in the overview (logical pixels).
inline constexpr SceneSpring overviewViewSpring{500.0, 1.0, 0.5, 5.0};
// The session splash fading out once the desktop is up (in units of its alpha).
inline constexpr SceneSpring splashFadeSpring{120.0, 1.0, 0.002, 0.02};
// A press that moves further than this drags the window instead of clicking it.
inline constexpr double overviewDragThreshold = 6.0;
// A window dragged this close to the screen's edge slides the overview along,
// faster the closer it is: up to this many logical pixels a second.
inline constexpr double overviewDragEdge = 48.0;
inline constexpr double overviewDragSpeed = 900.0;
// Scroll distance per workspace step: a wheel's notch, and for two fingers on
// a touchpad, which report every bit they move.
inline constexpr double overviewScrollStep = 15.0;
inline constexpr double overviewFingerStep = 60.0;

} // namespace LunaDash::WindowTuning
