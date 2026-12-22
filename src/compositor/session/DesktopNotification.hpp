#pragma once

#include <string>

typedef struct sd_bus sd_bus;

namespace LunaDash {

// Shows a desktop notification through org.freedesktop.Notifications on the
// session bus `bus` (the shell's notification daemon). Best effort: without a
// bus or a daemon the notification is dropped. `summary` and `body` are shown
// as supplied by the caller.
void sendDesktopNotification(sd_bus *bus, const std::string &summary,
                             const std::string &body, const std::string &icon);

} // namespace LunaDash
