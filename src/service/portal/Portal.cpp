#include "service/portal/Portal.hpp"

#include "core/dbus/BusConnection.hpp"
#include "core/log/Log.hpp"
#include "service/portal/SettingsPortal.hpp"

#include <systemd/sd-bus.h>

#include <cstring>

namespace LunaDash {
namespace {

constexpr char kPortalService[] =
    "org.freedesktop.impl.portal.desktop.lunadash";

// Losing the service name or the bus ends the portal.
int stopLoop(sd_bus_message *message, void *data, sd_bus_error *) {
  const char *name = nullptr;
  if (sd_bus_message_is_signal(message, "org.freedesktop.DBus", "NameLost") &&
      (sd_bus_message_read(message, "s", &name) < 0 ||
       std::strcmp(name, kPortalService) != 0))
    return 0;
  static_cast<kwx::EventLoop *>(data)->stop();
  return 0;
}

} // namespace

int runPortal(int argc, char **argv) { return Portal{}.run(argc, argv); }

int Portal::run(int argc, char **argv) {
  (void)argc;
  (void)argv;
  auto loop = kwx::EventLoop::create();
  auto bus = loop ? BusConnection::session(*loop) : nullptr;
  if (!bus) {
    logCritical("LunaDash portal: session bus unavailable.");
    return 2;
  }
  SettingsPortal settings(*loop, bus->bus());
  if (const int result = settings.registerObject(); result < 0) {
    logCritical("LunaDash portal: cannot export interfaces: %s",
                std::strerror(-result));
    return 4;
  }
  sd_bus_match_signal(bus->bus(), nullptr, "org.freedesktop.DBus",
                      "/org/freedesktop/DBus", "org.freedesktop.DBus",
                      "NameLost", stopLoop, loop.get());
  sd_bus_match_signal(
      bus->bus(), nullptr, nullptr, "/org/freedesktop/DBus/Local",
      "org.freedesktop.DBus.Local", "Disconnected", stopLoop, loop.get());
  if (const int result = sd_bus_request_name(bus->bus(), kPortalService, 0);
      result < 0) {
    logCritical("LunaDash portal could not own its D-Bus service name: %s",
                std::strerror(-result));
    return 3;
  }
  logInfo("LunaDash portal ready: Settings v2");
  loop->run();
  return 3;
}

} // namespace LunaDash
