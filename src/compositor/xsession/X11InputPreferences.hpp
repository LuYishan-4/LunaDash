#pragma once

#include <nlohmann/json_fwd.hpp>

namespace kwx::x11 {
class Input;
}

namespace LunaDash {

// Sets every mouse and touchpad up as the desktop preferences say, through
// the libinput driver's device properties; what a preference leaves unset
// keeps the device's default.
void applyPointerPreferences(kwx::x11::Input &input,
                             const nlohmann::json &preferences);

} // namespace LunaDash
