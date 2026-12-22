#pragma once

#include <functional>

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace kwx::scene {
class Tree;
}

namespace LunaDash {

struct SceneAnimationRectangle {
  int left = 0;
  int top = 0;
  int width = 0;
  int height = 0;

  bool valid() const { return width > 0 && height > 0; }
  bool sameSize(const SceneAnimationRectangle &other) const {
    return width == other.width && height == other.height;
  }
  SceneAnimationRectangle translated(int dx, int dy) const {
    return {left + dx, top + dy, width, height};
  }
  friend bool operator==(const SceneAnimationRectangle &,
                         const SceneAnimationRectangle &) = default;
};


// A damped spring (unit mass). Interrupted motions keep their velocity.
struct SceneSpring {
  double stiffness = 800.0;
  // 1 is critically damped; below 1 overshoots.
  double dampingRatio = 1.0;
  // Settled once the remaining distance (logical pixels) and the speed
  // (pixels per second) are below these.
  double restDistance = 0.5;
  double restSpeed = 10.0;
};

// Advances a spring by `seconds`: `offset` is the value minus its target. Exact for
// any step length, so the motion does not depend on the frame rate.
void stepSceneSpring(double &offset, double &velocity, const SceneSpring &spring,
                     double seconds);

struct SceneAnimationOptions {
  // Fades and the close animation; 0 disables all animation.
  int duration = 220;
  int closeDuration = 150;
  int enterOffset = 12;
  double focusOpacity = 1.0;
  double exitScale = 0.90;
  // A new window grows from this scale.
  double openScale = 0.92;
  SceneSpring windowOpen;
  // Every displacement of a window: layout moves and resizes, workspace slides.
  SceneSpring windowMovement;
  // A window becoming maximized or fullscreen, or leaving it: slower, so the
  // change reads as one continuous motion.
  SceneSpring windowMaximize{310.0};
};

// KrakenWX scene implementation for the generic window-animation template.
// Policy is supplied by WindowTemplate; this class only executes it.
// Geometry moves on springs; opacity follows `duration`, easing out.
class SceneAnimation final {
public:
  SceneAnimation() = default;
  ~SceneAnimation();

  void configure(const SceneAnimationOptions &options);
  // Snapshots of opening windows are drawn in this tree.
  void setSnapshotLayer(kwx::scene::Tree *layer) { snapshotLayer_ = layer; }
  // A live animation that changes the window's size without a snapshot (the
  // client's buffers are explicitly synchronized) reports its rectangle each
  // frame, so the caller can stretch the live buffers to it; nullptr when the
  // animation ends.
  using ResizeHook =
      std::function<void(kwx::scene::Tree *, const SceneAnimationRectangle *)>;
  void setResizeHook(ResizeHook hook) { resizeHook_ = std::move(hook); }
  // What moves a window: a layout change, or a window being maximized or made
  // fullscreen (the windowMaximize spring), which also pushes the others away.
  enum class Relayout { Layout, Maximize };
  // A new window: grows from openScale while it fades in, or moves in by
  // enterOffset when no snapshot of it can be taken.
  void open(kwx::scene::Tree *tree, const SceneAnimationRectangle &geometry);
  // Fades in while moving from geometry offset by (dx, dy) to geometry; with
  // `fade` false it only moves (workspace slides, windows coming back from
  // beside a maximized one).
  void open(kwx::scene::Tree *tree, const SceneAnimationRectangle &geometry, int dx,
            int dy, bool fade = true, Relayout kind = Relayout::Layout);
  void close(kwx::scene::Tree *source, kwx::scene::Tree *parent);
  // Fades a snapshot out where it is, at its size: a surface over the whole
  // screen, which shrinking would make the screen itself seem to jerk.
  void fadeOut(kwx::scene::Tree *source, kwx::scene::Tree *parent);
  // Fades a snapshot out while it slides by (dx, dy) instead of shrinking;
  // with `fade` false it stays opaque.
  void close(kwx::scene::Tree *source, kwx::scene::Tree *parent, int dx, int dy,
             bool fade = true);
  // A workspace switch, or a window pushed off by a maximized one: moves the
  // window itself from geometry by (dx, dy) and hides it (disables its node)
  // once it settles. Unlike close() it takes no snapshot, so clients using
  // explicit synchronization slide too. Returns false when nothing animates;
  // the caller then hides the window itself.
  bool slideOut(kwx::scene::Tree *tree, const SceneAnimationRectangle &geometry,
                int dx, int dy, Relayout kind = Relayout::Layout);
  // True while slideOut() is moving `tree` away.
  bool slidingOut(kwx::scene::Tree *tree) const;
  // True while an animation sets the opacity of `tree`'s buffers (a fade, or a
  // snapshot shown in its place): others must leave it alone meanwhile.
  bool ownsOpacity(kwx::scene::Tree *tree) const;
  // Turns a slide-out around: the window springs back to where it was.
  void returnHome(kwx::scene::Tree *tree);
  // Moves the destination of a running animation (a layer surface that was laid out again).
  void retarget(kwx::scene::Tree *tree, const SceneAnimationRectangle &geometry);
  int duration() const { return duration_; }
  // The live window moves and is stretched to each step's size; `spring`
  // replaces the spring for this motion.
  void relayout(kwx::scene::Tree *tree, const SceneAnimationRectangle &previous,
                const SceneAnimationRectangle &geometry, bool animate = true,
                const SceneSpring *spring = nullptr,
                Relayout kind = Relayout::Layout);
  void focus(kwx::scene::Tree *tree, const SceneAnimationRectangle &geometry);
  void cancel(kwx::scene::Tree *tree);
  void clear();
  int activeCount() const;
  // Steps every animation to `presentNs` (CLOCK_MONOTONIC), the time the
  // next frame is expected on screen.
  void advance(std::uint64_t presentNs);
  void advance();
  SceneAnimationRectangle
  visualGeometry(kwx::scene::Tree *tree,
                 const SceneAnimationRectangle &fallback) const;

  // Spring motion of a rectangle toward a target, one spring per edge value.
  struct Motion {
    SceneSpring spring;
    SceneAnimationRectangle target;
    // Current value minus target, per left/top/width/height.
    std::array<double, 4> offset{};
    std::array<double, 4> velocity{};
    double initialDistance = 0.0;

    void start(const SceneSpring &parameters, const SceneAnimationRectangle &from,
               const SceneAnimationRectangle &to);
    // A new target; the current position and velocity carry over.
    void retarget(const SceneAnimationRectangle &to);
    void step(double seconds);
    bool settled() const;
    // 0 at the start, 1 at the target (approximately, with overshoot).
    double progress() const;
    SceneAnimationRectangle current() const;
  };

private:
  struct LiveState;
  struct SnapshotState;

  void setDuration(int milliseconds);
  void applyLive(LiveState *state, std::uint64_t nowNs);
  void finishLive(kwx::scene::Tree *tree, LiveState *state, bool restore = true);
  void startLive(LiveState *state);
  bool openWithSnapshot(kwx::scene::Tree *tree, const SceneAnimationRectangle &geometry);
  SnapshotState *createSnapshot(kwx::scene::Tree *source, kwx::scene::Tree *parent,
                                const SceneAnimationRectangle &geometry);
  void destroySnapshot(SnapshotState *state);
  void applySnapshot(SnapshotState *state,
                     const SceneAnimationRectangle &geometry, double opacity);

  std::unordered_map<kwx::scene::Tree *, LiveState *> live_;
  std::vector<SnapshotState *> snapshots_;
  kwx::scene::Tree *snapshotLayer_ = nullptr;
  ResizeHook resizeHook_;
  int duration_ = 220;
  int closeDuration_ = 150;
  int enterOffset_ = 12;
  double focusOpacity_ = 1.0;
  double exitScale_ = 0.90;
  double openScale_ = 0.92;
  SceneSpring windowOpen_;
  SceneSpring windowMovement_;
  SceneSpring windowMaximize_;
};

} // namespace LunaDash
