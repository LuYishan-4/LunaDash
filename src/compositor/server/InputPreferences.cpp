#include "compositor/server/InputPreferences.hpp"

#include "compositor/input/InputSettings.hpp"
#include "config/desktop/PreferenceKeys.hpp"

#include <xkbcommon/xkbcommon.h>

#include <chrono>
#include <string_view>

namespace LunaDash {
namespace {

// XKB key names of the editing actions; the chord is LCTL + key.
const char *editingKeyName(std::string_view action) {
  return action == "copy"        ? "AC03"
         : action == "paste"     ? "AB04"
         : action == "cut"       ? "AB02"
         : action == "selectAll" ? "AC01"
                                 : nullptr;
}

// XKB keycodes are evdev codes offset by 8.
constexpr xkb_keycode_t kEvdevOffset = 8;

xkb_mod_mask_t numLockMask(xkb_keymap *keymap) {
  const xkb_mod_index_t index =
      keymap ? xkb_keymap_mod_get_index(keymap, XKB_MOD_NAME_NUM)
             : XKB_MOD_INVALID;
  return index == XKB_MOD_INVALID ? 0 : xkb_mod_mask_t{1} << index;
}

} // namespace

kwx::wayland::DeviceConfig
pointerPreferences(const kwx::wayland::InputDevice &device,
                   const nlohmann::json &preferences) {
  const bool touchpad = device.touchpad();
  const auto &keys =
      touchpad ? Preference::touchpadMotion : Preference::mouseMotion;
  kwx::wayland::DeviceConfig config;
  if (const auto set = preferences.find(keys.acceleration);
      set != preferences.end() && set->is_boolean())
    config.accelProfile = set->get<bool>()
                              ? kwx::wayland::AccelProfile::Adaptive
                              : kwx::wayland::AccelProfile::Flat;
  if (const auto speed = preferences.find(keys.speed);
      speed != preferences.end() && speed->is_number())
    config.accelSpeed = speed->get<double>() / 100.0;
  if (const auto natural = preferences.find(keys.naturalScroll);
      natural != preferences.end() && natural->is_boolean())
    config.naturalScroll = natural->get<bool>();
  if (!touchpad)
    return config;
  if (const auto tap = preferences.find(Preference::touchpadTap);
      tap != preferences.end() && tap->is_boolean())
    config.tap = tap->get<bool>();
  if (const auto dwt = preferences.find(Preference::touchpadDisableWhileTyping);
      dwt != preferences.end() && dwt->is_boolean())
    config.disableWhileTyping = dwt->get<bool>();
  return config;
}

bool applyKeyboardPreferences(kwx::wayland::Seat &seat,
                              const nlohmann::json &preferences, bool first,
                              std::string *error) {
  kwx::wayland::Keyboard &keyboard = seat.keyboard();
  const std::string layout = keyboardLayoutPreference(
      preferenceValue(preferences, Preference::keyboardLayout));
  // Num Lock starts on, then stays as the user left it.
  const bool numLock = first || (keyboard.modifiers().locked &
                                 numLockMask(keyboard.keymap())) != 0;
  if (!keyboard.setKeymap({"evdev", "pc105", layout, "", ""})) {
    if (error)
      *error = "Could not compile the XKB keymap.";
    return false;
  }
  if (const auto mask = numLockMask(keyboard.keymap()); numLock && mask)
    keyboard.setModifiers({0, 0, mask, keyboard.modifiers().group});
  seat.setRepeatInfo(keyboardRepeatRate(), keyboardRepeatDelay());
  return true;
}

bool sendEditingKeyChord(kwx::wayland::Seat &seat, const std::string &action,
                         std::string *error) {
  if (!seat.keyboardFocus()) {
    *error = "No application has keyboard focus.";
    return false;
  }
  kwx::wayland::Keyboard &keyboard = seat.keyboard();
  const char *name = editingKeyName(action);
  if (!name) {
    *error = "Unknown key action.";
    return false;
  }
  if (!keyboard.keymap()) {
    *error = "No keymap is set.";
    return false;
  }
  const xkb_keycode_t ctrl = xkb_keymap_key_by_name(keyboard.keymap(), "LCTL");
  const xkb_keycode_t key = xkb_keymap_key_by_name(keyboard.keymap(), name);
  if (!ctrl || !key) {
    *error = "Keymap does not contain the requested keys.";
    return false;
  }
  const auto now = static_cast<std::uint32_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count());
  for (const auto &[code, pressed] :
       {std::pair{ctrl, true}, {key, true}, {key, false}, {ctrl, false}}) {
    keyboard.key(code - kEvdevOffset, pressed);
    seat.sendKey(now, code - kEvdevOffset, pressed);
  }
  return true;
}

} // namespace LunaDash
