#pragma once

#include <krakenwx/wayland/input/Input.hpp>
#include <krakenwx/wayland/seat/Seat.hpp>

#include <nlohmann/json.hpp>

#include <string>

namespace LunaDash {

// The touchpad's or the mouse's settings. Those never changed keep the
// device's own defaults: some touchpads, without buttons, need tap to click.
kwx::wayland::DeviceConfig
pointerPreferences(const kwx::wayland::InputDevice &device,
                   const nlohmann::json &preferences);
// The keyboard layout and repeat. Num Lock comes on the first time, then
// stays as it was.
bool applyKeyboardPreferences(kwx::wayland::Seat &seat,
                              const nlohmann::json &preferences, bool first,
                              std::string *error = nullptr);
// Sends Ctrl and the key of an editing action (copy, paste, cut, selectAll)
// to the focused client.
bool sendEditingKeyChord(kwx::wayland::Seat &seat, const std::string &action,
                         std::string *error);

} // namespace LunaDash
