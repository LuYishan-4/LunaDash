#pragma once

#include <krakenwx/core/EventLoop.hpp>
#include <krakenwx/core/UniqueFd.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <string>

typedef struct sd_bus sd_bus;
typedef struct sd_bus_error sd_bus_error;
typedef struct sd_bus_message sd_bus_message;
typedef struct sd_bus_slot sd_bus_slot;

namespace LunaDash {

// org.freedesktop.impl.portal.Settings: the appearance settings of config.toml,
// read again when the file changes.
class SettingsPortal final {
public:
  SettingsPortal(kwx::EventLoop &loop, sd_bus *bus);
  ~SettingsPortal();

  SettingsPortal(const SettingsPortal &) = delete;
  SettingsPortal &operator=(const SettingsPortal &) = delete;

  // Exports the interface on the bus; a negative errno when it cannot.
  int registerObject();

private:
  static int read(sd_bus_message *message, void *data, sd_bus_error *);
  static int readAll(sd_bus_message *message, void *data, sd_bus_error *);
  static int version(sd_bus *, const char *, const char *, const char *,
                     sd_bus_message *reply, void *, sd_bus_error *);

  void refresh();
  void watchSettings();
  void settingsChanged();

  sd_bus *bus_;
  sd_bus_slot *registration_ = nullptr;
  kwx::UniqueFd inotify_;
  std::unique_ptr<kwx::EventLoop::Source> inotifySource_;
  int watch_ = -1;
  std::unique_ptr<kwx::EventLoop::Timer> debounce_;
  std::unique_ptr<kwx::EventLoop::Timer> refreshTimer_;
  std::map<std::string, std::uint32_t> values_;
};

} // namespace LunaDash
