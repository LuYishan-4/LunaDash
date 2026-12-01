#include "compositor/input/Pointer.hpp"
#include "compositor/wayland/wlroots/WlrootsHeaders.hpp"
#include "config/desktop/PreferenceKeys.hpp"

extern "C" {
#include <libinput.h>
#include <wlr/backend/libinput.h>
}

namespace LunaDash {

void applyPointerPreferences(wlr_input_device *input,
                             const nlohmann::json &preferences) {
  if (!wlr_input_device_is_libinput(input))
    return;
  auto *device = wlr_libinput_get_device_handle(input);
  const bool touchpad = libinput_device_config_tap_get_finger_count(device) > 0;
  const auto &keys =
      touchpad ? Preference::touchpadMotion : Preference::mouseMotion;

  if (libinput_device_config_accel_is_available(device)) {
    auto profile = libinput_device_config_accel_get_default_profile(device);
    if (const auto set = preferences.find(keys.acceleration);
        set != preferences.end())
      profile = set->get<bool>() ? LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE
                                 : LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT;
    if (libinput_device_config_accel_get_profiles(device) & profile)
      libinput_device_config_accel_set_profile(device, profile);
    const auto speed = preferences.find(keys.speed);
    libinput_device_config_accel_set_speed(
        device, speed != preferences.end()
                    ? speed->get<double>() / 100.0
                    : libinput_device_config_accel_get_default_speed(device));
  }
  if (libinput_device_config_scroll_has_natural_scroll(device))
    libinput_device_config_scroll_set_natural_scroll_enabled(
        device,
        preferences.value(
            keys.naturalScroll,
            libinput_device_config_scroll_get_default_natural_scroll_enabled(
                device) != 0));
  if (!touchpad)
    return;
  libinput_device_config_tap_set_enabled(
      device, preferences.value(
                  Preference::touchpadTap,
                  libinput_device_config_tap_get_default_enabled(device) ==
                      LIBINPUT_CONFIG_TAP_ENABLED)
                  ? LIBINPUT_CONFIG_TAP_ENABLED
                  : LIBINPUT_CONFIG_TAP_DISABLED);
  if (libinput_device_config_dwt_is_available(device))
    libinput_device_config_dwt_set_enabled(
        device, preferences.value(
                    Preference::touchpadDisableWhileTyping,
                    libinput_device_config_dwt_get_default_enabled(device) ==
                        LIBINPUT_CONFIG_DWT_ENABLED)
                    ? LIBINPUT_CONFIG_DWT_ENABLED
                    : LIBINPUT_CONFIG_DWT_DISABLED);
}

} // namespace LunaDash
