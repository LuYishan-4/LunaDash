#include "compositor/session/DesktopNotification.hpp"

#include <systemd/sd-bus.h>

namespace LunaDash {

void sendDesktopNotification(sd_bus *bus, const std::string &summary,
                             const std::string &body, const std::string &icon) {
  if (!bus)
    return;
  sd_bus_message *message = nullptr;
  int result = sd_bus_message_new_method_call(
      bus, &message, "org.freedesktop.Notifications",
      "/org/freedesktop/Notifications", "org.freedesktop.Notifications",
      "Notify");
  // No reply needed, and no daemon started for it: a missing daemon simply
  // means no notification.
  if (result >= 0)
    result = sd_bus_message_append(message, "susssasa{sv}i", "LunaDash", 0U,
                                   icon.c_str(), summary.c_str(), body.c_str(),
                                   0, 1, "desktop-entry", "s", "lunadash", -1);
  if (result >= 0)
    result = sd_bus_message_set_expect_reply(message, 0);
  if (result >= 0)
    result = sd_bus_message_set_auto_start(message, 0);
  if (result >= 0)
    sd_bus_send(bus, message, nullptr);
  sd_bus_message_unref(message);
}

} // namespace LunaDash
