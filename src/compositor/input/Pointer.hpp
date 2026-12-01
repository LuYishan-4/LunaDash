#pragma once

#include <nlohmann/json.hpp>

struct wlr_input_device;

namespace LunaDash {

// Applies the touchpad's or the mouse's settings. Those never changed keep the
// device's own defaults: some touchpads, without buttons, need tap to click.
void applyPointerPreferences(wlr_input_device *device,
                             const nlohmann::json &preferences);

} // namespace LunaDash
