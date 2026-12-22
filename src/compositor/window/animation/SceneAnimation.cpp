#include "compositor/window/animation/SceneAnimation.hpp"
#include "core/log/StallTrace.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <unordered_map>
#include <utility>

#include <krakenwx/scene/Node.hpp>

namespace LunaDash {
namespace {
using Clock = std::chrono::steady_clock;


constexpr double maximumStepSeconds = 0.1;
// The crossfade from a relayout preview to the live window starts after this
// share of the motion; an opening window is revealed later.
constexpr double relayoutRevealStart = 0.4;
constexpr double openRevealStart = 0.6;
// Maximize and fullscreen: the old frame grows or shrinks most of the way, so
// the live window's final size never shows before the motion nears its end.
constexpr double maximizeRevealStart = 0.7;
// A closing window sinks by this much while it shrinks.
constexpr int closeDrop = 14;

std::uint64_t monotonicNow() {
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          Clock::now().time_since_epoch())
          .count());
}

double secondsBetween(std::uint64_t from, std::uint64_t to) {
  return to > from ? static_cast<double>(to - from) / 1e9 : 0.0;
}

double timeProgress(std::uint64_t started, std::uint64_t now,
                    int durationMilliseconds) {
  if (durationMilliseconds <= 0)
    return 1.0;
  return std::clamp(secondsBetween(started, now) * 1000.0 / durationMilliseconds,
                    0.0, 1.0);
}

double easeOutCubic(double progress) {
  return 1.0 - std::pow(1.0 - progress, 3.0);
}


SceneSpring sanitized(const SceneSpring &spring) {
  return {std::clamp(spring.stiffness, 1.0, 20000.0),
          std::clamp(spring.dampingRatio, 0.1, 3.0),
          std::clamp(spring.restDistance, 0.01, 4.0),
          std::clamp(spring.restSpeed, 0.1, 200.0)};
}

SceneAnimationRectangle interpolate(const SceneAnimationRectangle &from,
                                    const SceneAnimationRectangle &to,
                                    double progress) {
  const auto blend = [progress](int a, int b) {
    return static_cast<int>(std::lround(a + (b - a) * progress));
  };
  return {blend(from.left, to.left), blend(from.top, to.top),
          std::max(1, blend(from.width, to.width)),
          std::max(1, blend(from.height, to.height))};
}

SceneAnimationRectangle unite(const SceneAnimationRectangle &first,
                              const SceneAnimationRectangle &second) {
  if (!first.valid())
    return second;
  if (!second.valid())
    return first;
  const int left = std::min(first.left, second.left);
  const int top = std::min(first.top, second.top);
  const int right =
      std::max(first.left + first.width, second.left + second.width);
  const int bottom =
      std::max(first.top + first.height, second.top + second.height);
  return {left, top, right - left, bottom - top};
}

SceneAnimationRectangle scaledAroundCenter(const SceneAnimationRectangle &rect,
                                           double scale) {
  const int width = std::max(1, static_cast<int>(std::lround(rect.width * scale)));
  const int height =
      std::max(1, static_cast<int>(std::lround(rect.height * scale)));
  return {rect.left + (rect.width - width) / 2,
          rect.top + (rect.height - height) / 2, width, height};
}
} // namespace

// Exact solution of x'' = -k x - 2 zeta sqrt(k) x' over `seconds`, so the
// result does not depend on the frame rate.
void stepSceneSpring(double &offset, double &velocity, const SceneSpring &spring,
                double seconds) {
  if (seconds <= 0.0)
    return;
  const double omega = std::sqrt(std::max(1e-6, spring.stiffness));
  const double zeta = std::max(0.0, spring.dampingRatio);
  const double x = offset;
  const double v = velocity;
  if (std::abs(zeta - 1.0) < 1e-6) {
    const double b = v + omega * x;
    const double decay = std::exp(-omega * seconds);
    offset = (x + b * seconds) * decay;
    velocity = (b - omega * (x + b * seconds)) * decay;
  } else if (zeta < 1.0) {
    const double damped = omega * std::sqrt(1.0 - zeta * zeta);
    const double b = (v + zeta * omega * x) / damped;
    const double decay = std::exp(-zeta * omega * seconds);
    const double cosine = std::cos(damped * seconds);
    const double sine = std::sin(damped * seconds);
    offset = decay * (x * cosine + b * sine);
    velocity = decay * ((b * damped - zeta * omega * x) * cosine -
                        (x * damped + zeta * omega * b) * sine);
  } else {
    const double root = omega * std::sqrt(zeta * zeta - 1.0);
    const double r1 = -zeta * omega + root;
    const double r2 = -zeta * omega - root;
    const double c1 = (v - r2 * x) / (r1 - r2);
    const double c2 = x - c1;
    const double e1 = std::exp(r1 * seconds);
    const double e2 = std::exp(r2 * seconds);
    offset = c1 * e1 + c2 * e2;
    velocity = c1 * r1 * e1 + c2 * r2 * e2;
  }
}

void SceneAnimation::Motion::start(const SceneSpring &parameters,
                                   const SceneAnimationRectangle &from,
                                   const SceneAnimationRectangle &to) {
  spring = parameters;
  target = to;
  offset = {static_cast<double>(from.left - to.left),
            static_cast<double>(from.top - to.top),
            static_cast<double>(from.width - to.width),
            static_cast<double>(from.height - to.height)};
  velocity = {};
  initialDistance = 0.0;
  for (const double value : offset)
    initialDistance = std::max(initialDistance, std::abs(value));
}

void SceneAnimation::Motion::retarget(const SceneAnimationRectangle &to) {
  offset[0] += target.left - to.left;
  offset[1] += target.top - to.top;
  offset[2] += target.width - to.width;
  offset[3] += target.height - to.height;
  target = to;
  initialDistance = 0.0;
  for (const double value : offset)
    initialDistance = std::max(initialDistance, std::abs(value));
}

void SceneAnimation::Motion::step(double seconds) {
  for (std::size_t axis = 0; axis < offset.size(); ++axis)
    stepSceneSpring(offset[axis], velocity[axis], spring, seconds);
}

bool SceneAnimation::Motion::settled() const {
  for (std::size_t axis = 0; axis < offset.size(); ++axis)
    if (std::abs(offset[axis]) >= spring.restDistance ||
        std::abs(velocity[axis]) >= spring.restSpeed)
      return false;
  return true;
}

double SceneAnimation::Motion::progress() const {
  if (initialDistance <= 0.0)
    return 1.0;
  double remaining = 0.0;
  for (const double value : offset)
    remaining = std::max(remaining, std::abs(value));
  return std::clamp(1.0 - remaining / initialDistance, 0.0, 1.0);
}

SceneAnimationRectangle SceneAnimation::Motion::current() const {
  const auto at = [this](std::size_t axis, int base) {
    return base + static_cast<int>(std::lround(offset[axis]));
  };
  return {at(0, target.left), at(1, target.top),
          std::max(1, at(2, target.width)), std::max(1, at(3, target.height))};
}

struct SceneAnimation::LiveState {
  kwx::scene::Tree *tree = nullptr;
  // Goes with the tree: the state finishes without restoring it.
  kwx::Signal<>::Connection destroying;
  Motion motion;
  std::uint64_t started = 0;
  std::uint64_t lastStep = 0;
  // The fade from initialOpacity (or of an opening snapshot); 0 for none.
  int fadeDuration = 0;
  SceneAnimationRectangle current;
  double initialOpacity = 1.0;
  double currentOpacity = 1.0;
  // How far the live window has replaced its preview; never decreases.
  double reveal = 0.0;
  // The share of a relayout's motion before the preview starts to fade.
  double revealStart = relayoutRevealStart;
  // The preview is the opening window's snapshot (scaled), not a relayout
  // preview (cropped).
  bool opening = false;
  // slideOut(): the window leaves `home` and its node is disabled once settled.
  bool hiding = false;
  SceneAnimationRectangle home;
  SnapshotState *preview = nullptr;
};

// A frozen copy of a window in `holder`, which is placed at the animated
// rectangle and scaled or cropped to it.
struct SceneAnimation::SnapshotState {
  LiveState *live = nullptr;
  std::unique_ptr<kwx::scene::Tree> holder;
  std::unique_ptr<kwx::scene::Snapshot> copy;
  kwx::Signal<>::Connection parentDestroying;
  std::uint64_t started = 0;
  std::uint64_t lastStep = 0;
  SceneAnimationRectangle original;
  SceneAnimationRectangle current;
  int parentOriginX = 0;
  int parentOriginY = 0;
  // Cropped to the animated rectangle instead of scaled into it, so text in
  // a resizing window keeps its proportions.
  bool crop = false;
  // A closing snapshot sliding on a spring (workspace changes, layers).
  bool moving = false;
  bool fade = true;
  Motion motion;
};

namespace {

// Where `node` is in layout coordinates.
std::pair<int, int> layoutOrigin(const kwx::scene::Node &node) {
  const kwx::Mat4 matrix = node.layoutMatrix();
  return {static_cast<int>(std::lround(matrix(0, 3))),
          static_cast<int>(std::lround(matrix(1, 3)))};
}

} // namespace

SceneAnimation::~SceneAnimation() { clear(); }

void SceneAnimation::setDuration(int milliseconds) {
  duration_ = std::clamp(milliseconds, 0, 600);
  if (duration_ == 0)
    clear();
}

void SceneAnimation::configure(const SceneAnimationOptions &options) {
  setDuration(options.duration);
  closeDuration_ = std::clamp(options.closeDuration, 0, 600);
  enterOffset_ = std::clamp(options.enterOffset, -100, 100);
  focusOpacity_ = std::clamp(options.focusOpacity, 0.0, 1.0);
  exitScale_ = std::clamp(options.exitScale, 0.5, 1.0);
  openScale_ = std::clamp(options.openScale, 0.5, 1.0);
  windowOpen_ = sanitized(options.windowOpen);
  windowMovement_ = sanitized(options.windowMovement);
  windowMaximize_ = sanitized(options.windowMaximize);
}

int SceneAnimation::activeCount() const {
  int count = static_cast<int>(live_.size());
  for (const auto *snapshot : snapshots_)
    if (!snapshot->live)
      ++count;
  return count;
}

SceneAnimationRectangle
SceneAnimation::visualGeometry(kwx::scene::Tree *tree,
                               const SceneAnimationRectangle &fallback) const {
  const auto found = live_.find(tree);
  if (found != live_.end()) {
    const auto *state = found->second;
    return state->preview ? state->preview->current : state->current;
  }
  return tree ? SceneAnimationRectangle{static_cast<int>(std::lround(tree->x())),
                                        static_cast<int>(std::lround(tree->y())),
                                        fallback.width, fallback.height}
              : fallback;
}

void SceneAnimation::startLive(LiveState *state) {
  state->started = monotonicNow();
  state->lastStep = state->started;
  live_.insert_or_assign(state->tree, state);
  state->destroying = state->tree->destroying.connect(
      [this, state] { finishLive(state->tree, state, false); });
  applyLive(state, state->started);
}

void SceneAnimation::applyLive(LiveState *state, std::uint64_t nowNs) {
  state->current = state->motion.current();
  const double faded =
      easeOutCubic(timeProgress(state->started, nowNs, state->fadeDuration));
  if (state->preview) {
    // The client is configured once at its final size. Its previous frame
    // moves through the animated rectangle while the live window fades in.
    const double begin = state->opening ? openRevealStart : state->revealStart;
    const double reveal =
        state->motion.settled()
            ? 1.0
            : std::clamp((state->motion.progress() - begin) / (1.0 - begin),
                         0.0, 1.0);
    state->reveal = std::max(state->reveal, reveal);
    // An opening window's snapshot, above it, stays opaque while the live
    // window fades in beneath it: fading both would show the desktop through
    // the window halfway.
    const double previewOpacity = state->opening ? faded : 1.0 - state->reveal;
    applySnapshot(state->preview, state->current, previewOpacity);
    state->currentOpacity = state->reveal;
    state->tree->setPosition(static_cast<float>(state->motion.target.left),
                             static_cast<float>(state->motion.target.top));
  } else {
    state->currentOpacity =
        state->initialOpacity + (1.0 - state->initialOpacity) * faded;
    state->tree->setPosition(static_cast<float>(state->current.left),
                             static_cast<float>(state->current.top));
    // No previous frame to show: the live buffers follow the size instead.
    if (resizeHook_ && !state->hiding)
      resizeHook_(state->tree, &state->current);
  }
  if (state->preview || state->initialOpacity != 1.0)
    state->tree->setOpacity(
        static_cast<float>(std::clamp(state->currentOpacity, 0.0, 1.0)));
}

void SceneAnimation::finishLive(kwx::scene::Tree *tree, LiveState *state,
                                bool restore) {
  const auto found = live_.find(tree);
  if (found == live_.end() || found->second != state)
    return;
  live_.erase(found);
  if (resizeHook_ && !state->preview)
    resizeHook_(tree, nullptr);
  if (restore) {
    tree->setOpacity(1.0f);
    // A window that slid out returns to its place, hidden or about to be shown.
    const auto &position = state->hiding ? state->home : state->motion.target;
    tree->setPosition(static_cast<float>(position.left),
                      static_cast<float>(position.top));
  }
  if (state->preview)
    destroySnapshot(state->preview);
  delete state;
}

void SceneAnimation::open(kwx::scene::Tree *tree,
                          const SceneAnimationRectangle &geometry) {
  if (!tree)
    return;
  cancel(tree);
  if (duration_ <= 0)
    return;
  if (openScale_ < 1.0 && openWithSnapshot(tree, geometry))
    return;
  open(tree, geometry, 0, enterOffset_);
}

bool SceneAnimation::openWithSnapshot(kwx::scene::Tree *tree,
                                      const SceneAnimationRectangle &geometry) {
  if (!snapshotLayer_ || !geometry.valid())
    return false;
  auto *preview = createSnapshot(tree, snapshotLayer_, geometry);
  if (!preview)
    return false;
  auto *state = new LiveState;
  state->tree = tree;
  state->motion.start(windowOpen_, scaledAroundCenter(geometry, openScale_),
                      geometry);
  state->fadeDuration = duration_;
  state->initialOpacity = 0.0;
  state->opening = true;
  state->preview = preview;
  preview->live = state;
  startLive(state);
  return true;
}

void SceneAnimation::open(kwx::scene::Tree *tree,
                          const SceneAnimationRectangle &geometry, int dx,
                          int dy, bool fade) {
  if (!tree)
    return;
  cancel(tree);
  if (duration_ <= 0)
    return;
  auto *state = new LiveState;
  state->tree = tree;
  state->motion.start(fade ? windowOpen_ : windowMovement_,
                      geometry.translated(dx, dy), geometry);
  state->initialOpacity = fade ? 0.0 : 1.0;
  state->fadeDuration = fade ? duration_ : 0;
  startLive(state);
}

void SceneAnimation::focus(kwx::scene::Tree *tree,
                           const SceneAnimationRectangle &geometry) {
  // A focus opacity of 1 means no focus feedback here; the shell and window
  // decorations show focus.
  if (!tree || duration_ <= 0 || focusOpacity_ >= 1.0 || live_.contains(tree))
    return;
  auto *state = new LiveState;
  state->tree = tree;
  state->motion.start(windowMovement_, geometry, geometry);
  state->initialOpacity = focusOpacity_;
  state->fadeDuration = duration_;
  startLive(state);
}

void SceneAnimation::relayout(kwx::scene::Tree *tree,
                              const SceneAnimationRectangle &previous,
                              const SceneAnimationRectangle &geometry,
                              kwx::scene::Tree *overlay, bool animate,
                              const SceneSpring *spring, Relayout kind) {
  if (!tree)
    return;
  const bool maximize = kind == Relayout::Maximize;
  const SceneSpring movement = spring ? sanitized(*spring)
                               : maximize ? windowMaximize_
                                          : windowMovement_;
  const double revealStart =
      maximize ? maximizeRevealStart : relayoutRevealStart;
  if (!animate || duration_ <= 0 || !previous.valid()) {
    cancel(tree);
    tree->setPosition(static_cast<float>(geometry.left),
                      static_cast<float>(geometry.top));
    return;
  }
  const auto found = live_.find(tree);
  auto *old = found == live_.end() ? nullptr : found->second;
  // Where the window is drawn, which a drag may have moved off its slot.
  const auto from = visualGeometry(tree, previous);
  if ((old && old->motion.target == geometry) || (!old && from == geometry))
    return;
  const bool resize = !from.sameSize(geometry);

  if (old) {
    // Interrupted: continue from the current position with the current
    // velocity instead of starting over.
    if (resize && !old->preview) {
      tree->setOpacity(1.0f);
      if (auto *preview = createSnapshot(tree, overlay, old->current)) {
        preview->crop = true;
        preview->live = old;
        old->preview = preview;
        old->reveal = 0.0;
        old->initialOpacity = 1.0;
        old->fadeDuration = 0;
      }
    }
    if (!old->opening) {
      old->motion.spring = movement;
      old->revealStart = revealStart;
    }
    old->motion.retarget(geometry);
    applyLive(old, monotonicNow());
    return;
  }

  SnapshotState *preview = nullptr;
  if (resize) {
    preview = createSnapshot(tree, overlay, from);
    if (preview)
      preview->crop = true;
  }
  auto *state = new LiveState;
  state->tree = tree;
  state->motion.start(movement, from, geometry);
  state->revealStart = revealStart;
  state->preview = preview;
  if (preview)
    preview->live = state;
  startLive(state);
}

SceneAnimation::SnapshotState *
SceneAnimation::createSnapshot(kwx::scene::Tree *source,
                               kwx::scene::Tree *parent,
                               const SceneAnimationRectangle &geometry) {
  StallTrace::Section trace("snapshot");
  if (!source || !parent || !source->enabled())
    return nullptr;
  const auto bounds = source->contentBounds();
  if (bounds.width <= 0 || bounds.height <= 0)
    return nullptr;
  const auto [sourceX, sourceY] = layoutOrigin(*source);
  const auto [parentX, parentY] = layoutOrigin(*parent);
  auto *state = new SnapshotState;
  state->holder = std::make_unique<kwx::scene::Tree>(*parent);
  state->holder->setInput(false);
  state->copy = std::make_unique<kwx::scene::Snapshot>(*source, *state->holder);
  // The copy keeps the source's transform, at the holder's origin.
  state->copy->tree().setPosition(0, 0);
  state->copy->tree().setOpacity(1.0f);
  state->parentDestroying = parent->destroying.connect([this, state] {
    if (state->live)
      state->live->preview = nullptr;
    std::erase(snapshots_, state);
    delete state;
  });
  state->parentOriginX = parentX;
  state->parentOriginY = parentY;
  state->original =
      geometry.valid()
          ? geometry
          : SceneAnimationRectangle{
                sourceX, sourceY,
                static_cast<int>(std::lround(bounds.x + bounds.width)),
                static_cast<int>(std::lround(bounds.y + bounds.height))};
  state->current = state->original;
  state->started = monotonicNow();
  state->lastStep = state->started;
  snapshots_.push_back(state);
  applySnapshot(state, state->original, 1.0);
  return state;
}

void SceneAnimation::applySnapshot(SnapshotState *state,
                                   const SceneAnimationRectangle &geometry,
                                   double opacity) {
  state->current = geometry;
  auto &holder = *state->holder;
  holder.setPosition(static_cast<float>(geometry.left - state->parentOriginX),
                     static_cast<float>(geometry.top - state->parentOriginY));
  holder.setOpacity(static_cast<float>(std::clamp(opacity, 0.0, 1.0)));
  if (state->crop) {
    // Show the previous frame at its own size, cut to the animated rectangle.
    holder.setClip(kwx::render::Box{0, 0, static_cast<float>(geometry.width),
                                    static_cast<float>(geometry.height)});
    return;
  }
  const double scaleX =
      static_cast<double>(geometry.width) / std::max(1, state->original.width);
  const double scaleY = static_cast<double>(geometry.height) /
                        std::max(1, state->original.height);
  holder.setTransform(kwx::Mat4::scale(static_cast<float>(scaleX),
                                       static_cast<float>(scaleY)));
}

void SceneAnimation::destroySnapshot(SnapshotState *state) {
  std::erase(snapshots_, state);
  if (state->live)
    state->live->preview = nullptr;
  delete state;
}

void SceneAnimation::close(kwx::scene::Tree *source, kwx::scene::Tree *parent) {
  close(source, parent, 0, 0);
}

void SceneAnimation::close(kwx::scene::Tree *source, kwx::scene::Tree *parent,
                           int dx, int dy, bool fade) {
  if (!source || duration_ <= 0)
    return;
  const auto found = live_.find(source);
  auto *live = found == live_.end() ? nullptr : found->second;
  if (live && live->preview)
    source = live->preview->holder.get();
  auto *snapshot =
      createSnapshot(source, parent,
                     live ? visualGeometry(live->tree, live->current)
                          : SceneAnimationRectangle{});
  if (!snapshot || (!dx && !dy))
    return;
  snapshot->moving = true;
  snapshot->fade = fade;
  snapshot->motion.start(fade ? windowOpen_ : windowMovement_,
                         snapshot->original,
                         snapshot->original.translated(dx, dy));
}

bool SceneAnimation::slideOut(kwx::scene::Tree *tree,
                              const SceneAnimationRectangle &geometry, int dx,
                              int dy) {
  if (!tree || duration_ <= 0 || (!dx && !dy))
    return false;
  const auto from = visualGeometry(tree, geometry);
  cancel(tree);
  auto *state = new LiveState;
  state->tree = tree;
  state->hiding = true;
  state->home = geometry;
  state->motion.start(windowMovement_, from, from.translated(dx, dy));
  startLive(state);
  return true;
}

bool SceneAnimation::ownsOpacity(kwx::scene::Tree *tree) const {
  const auto found = live_.find(tree);
  return found != live_.end() &&
         (found->second->preview || found->second->initialOpacity != 1.0);
}

bool SceneAnimation::slidingOut(kwx::scene::Tree *tree) const {
  const auto found = live_.find(tree);
  return found != live_.end() && found->second->hiding;
}

void SceneAnimation::returnHome(kwx::scene::Tree *tree) {
  const auto found = live_.find(tree);
  if (found == live_.end() || !found->second->hiding)
    return;
  auto *state = found->second;
  state->hiding = false;
  state->motion.retarget(state->home);
  applyLive(state, monotonicNow());
}

void SceneAnimation::retarget(kwx::scene::Tree *tree,
                              const SceneAnimationRectangle &geometry) {
  const auto found = live_.find(tree);
  if (found == live_.end())
    return;
  auto *state = found->second;
  if (state->motion.target == geometry)
    return;
  state->motion.retarget(geometry);
  applyLive(state, monotonicNow());
}

void SceneAnimation::advance() { advance(monotonicNow()); }

void SceneAnimation::advance(std::uint64_t presentNs) {
  // Follow output presentation cadence; no independent timer redraws idle
  // frames. Several outputs may advance with their own present times: each
  // animation only moves forward in time.
  std::vector<LiveState *> live;
  live.reserve(live_.size());
  for (const auto &[tree, state] : live_) {
    (void)tree;
    live.push_back(state);
  }
  for (auto *state : live) {
    state->motion.step(std::min(maximumStepSeconds,
                                secondsBetween(state->lastStep, presentNs)));
    state->lastStep = std::max(state->lastStep, presentNs);
    if (state->motion.settled() &&
        timeProgress(state->started, presentNs, state->fadeDuration) >= 1.0) {
      auto *tree = state->tree;
      const bool hide = state->hiding;
      finishLive(tree, state);
      if (hide)
        tree->setEnabled(false);
    } else
      applyLive(state, presentNs);
  }

  const auto snapshots = snapshots_;
  for (auto *state : snapshots) {
    if (state->live)
      continue;
    if (state->moving) {
      state->motion.step(std::min(maximumStepSeconds,
                                  secondsBetween(state->lastStep, presentNs)));
      state->lastStep = std::max(state->lastStep, presentNs);
      if (state->motion.settled()) {
        destroySnapshot(state);
        continue;
      }
      applySnapshot(state, state->motion.current(),
                    state->fade ? 1.0 - state->motion.progress() : 1.0);
      continue;
    }
    const double progress =
        timeProgress(state->started, presentNs, closeDuration_);
    if (progress >= 1.0) {
      destroySnapshot(state);
      continue;
    }
    const double eased = progress * progress * progress;
    const auto &from = state->original;
    auto target = scaledAroundCenter(from, exitScale_);
    target.top += closeDrop;
    applySnapshot(state, interpolate(from, target, eased), 1.0 - eased);
  }
}

void SceneAnimation::cancel(kwx::scene::Tree *tree) {
  const auto found = live_.find(tree);
  if (found != live_.end())
    finishLive(tree, found->second);
}

void SceneAnimation::clear() {
  std::vector<kwx::scene::Tree *> trees;
  trees.reserve(live_.size());
  for (const auto &[tree, state] : live_) {
    (void)state;
    trees.push_back(tree);
  }
  for (auto *tree : trees)
    cancel(tree);
  const auto snapshots = snapshots_;
  for (auto *state : snapshots)
    destroySnapshot(state);
}
} // namespace LunaDash
