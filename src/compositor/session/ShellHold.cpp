#include "compositor/session/ShellHold.hpp"

#include "compositor/window/WindowTuning.hpp"

#include <algorithm>
#include <cmath>

namespace LunaDash {

void ShellHold::keep(kwx::scene::Tree &surface) {
  if (!surface.parent())
    return;
  auto copy = std::make_unique<kwx::scene::Snapshot>(surface, *surface.parent());
  copy->tree().placeAbove(surface);
  copy->tree().setInput(false);
  copies_.push_back(std::move(copy));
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
  for (const auto &copy : copies_)
    copy->tree().setOpacity(static_cast<float>(std::clamp(opacity_, 0.0, 1.0)));
  return true;
}

} // namespace LunaDash
