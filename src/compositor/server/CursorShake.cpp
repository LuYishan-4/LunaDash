#include "compositor/server/CursorShake.hpp"

#include "krakenwx/anim/Spring.hpp"

#include <algorithm>
#include <cmath>

namespace LunaDash {
namespace {

using namespace std::chrono_literals;

constexpr auto kShakeWindow = 800ms;
// Travel over the span it covers that counts as a shake.
constexpr double kShakeRatio = 3.5;
constexpr double kMinimumSpan = 50.0;
constexpr double kMaximumGrowth = 4.0;
// The cursor stays grown this long after the last shake.
constexpr auto kHold = 400ms;
constexpr kwx::anim::Spring kGrowthSpring{350.0, 0.85, 0.005, 0.05};

int sign(double value) { return (value > 0) - (value < 0); }

} // namespace

bool CursorShake::moved(double x, double y, Clock::time_point now) {
  const Sample sample{now, x, y};
  if (!strokes_.empty() && strokes_.back().x == x && strokes_.back().y == y)
    return false;
  // A move on in the same direction extends the stroke.
  if (strokes_.size() >= 2) {
    Sample &last = strokes_.back();
    const Sample &before = strokes_[strokes_.size() - 2];
    if (sign(last.x - before.x) == sign(x - last.x) &&
        sign(last.y - before.y) == sign(y - last.y))
      last = sample;
    else
      strokes_.push_back(sample);
  } else {
    strokes_.push_back(sample);
  }
  while (now - strokes_.front().time > kShakeWindow)
    strokes_.pop_front();

  double path = 0;
  double left = x, right = x, top = y, bottom = y;
  for (std::size_t i = 0; i < strokes_.size(); ++i) {
    const Sample &at = strokes_[i];
    left = std::min(left, at.x);
    right = std::max(right, at.x);
    top = std::min(top, at.y);
    bottom = std::max(bottom, at.y);
    if (i > 0)
      path += std::hypot(at.x - strokes_[i - 1].x, at.y - strokes_[i - 1].y);
  }
  const double span = std::hypot(right - left, bottom - top);
  if (span < kMinimumSpan || path / span < kShakeRatio)
    return false;
  // Starting from rest: the first step counts from now.
  if (growth_ == 1.0 && target_ == 1.0)
    lastStep_ = now;
  lastShake_ = now;
  target_ = std::max(target_,
                     std::min(kMaximumGrowth, 2.0 + path / span - kShakeRatio));
  return true;
}

bool CursorShake::advance(Clock::time_point now) {
  if (growth_ == 1.0 && target_ == 1.0)
    return false;
  const double seconds = std::clamp(
      std::chrono::duration<double>(now - lastStep_).count(), 0.0, 0.1);
  lastStep_ = now;
  if (target_ > 1.0 && now - lastShake_ > kHold)
    target_ = 1.0;
  double offset = growth_ - target_;
  kGrowthSpring.step(offset, speed_, seconds);
  const bool settled = kGrowthSpring.settled(offset, speed_);
  growth_ = settled ? target_ : std::max(1.0, target_ + offset);
  if (settled)
    speed_ = 0.0;
  return growth_ != 1.0 || target_ != 1.0;
}

} // namespace LunaDash
