#include "compositor/xsession/X11InputPreferences.hpp"

#include "config/desktop/PreferenceKeys.hpp"

#include "krakenwx/x11/input/Input.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>

namespace LunaDash {

namespace {

std::optional<bool> flag(const nlohmann::json &preferences, const char *key) {
  const auto found = preferences.find(key);
  if (found == preferences.end() || !found->is_boolean())
    return std::nullopt;
  return found->get<bool>();
}

void setFlag(kwx::x11::Input &input, int device, std::string_view property,
             std::optional<bool> value) {
  if (!value)
    return;
  const std::uint8_t on[] = {static_cast<std::uint8_t>(*value)};
  input.setProperty(device, property, on);
}

} // namespace

void applyPointerPreferences(kwx::x11::Input &input,
                             const nlohmann::json &preferences) {
  for (const kwx::x11::Input::Device &device : input.devices()) {
    if (!device.pointer)
      continue;
    const auto &keys =
        device.touchpad ? Preference::touchpadMotion : Preference::mouseMotion;
    if (const auto speed = preferences.find(keys.speed);
        speed != preferences.end() && speed->is_number()) {
      const float value[] = {static_cast<float>(speed->get<double>() / 100.0)};
      input.setProperty(device.id, "libinput Accel Speed", value);
    }
    if (const auto adaptive = flag(preferences, keys.acceleration)) {
      // Adaptive, flat, and custom where the driver has it.
      const std::uint8_t three[] = {*adaptive, !*adaptive, 0};
      if (!input.setProperty(device.id, "libinput Accel Profile Enabled",
                             three))
        input.setProperty(device.id, "libinput Accel Profile Enabled",
                          std::span(three, 2));
    }
    setFlag(input, device.id, "libinput Natural Scrolling Enabled",
            flag(preferences, keys.naturalScroll));
    if (!device.touchpad)
      continue;
    setFlag(input, device.id, "libinput Tapping Enabled",
            flag(preferences, Preference::touchpadTap));
    setFlag(input, device.id, "libinput Disable While Typing Enabled",
            flag(preferences, Preference::touchpadDisableWhileTyping));
  }
}

} // namespace LunaDash
