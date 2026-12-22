#include "service/portal/SettingsPortal.hpp"

#include "config/appearance/AppearancePalette.hpp"
#include "config/desktop/DesktopPreferenceStore.hpp"
#include "config/file/ConfigFile.hpp"

#include <systemd/sd-bus.h>

#include <array>
#include <chrono>
#include <string_view>

#include <sys/inotify.h>

namespace LunaDash {
namespace {

constexpr char kDesktopPath[] = "/org/freedesktop/portal/desktop";
constexpr char kSettingsInterface[] = "org.freedesktop.impl.portal.Settings";
constexpr char kAppearanceNamespace[] = "org.freedesktop.appearance";
constexpr auto kDebounce = std::chrono::milliseconds(100);
constexpr auto kRefreshInterval = std::chrono::seconds(30);

bool namespaceMatches(std::string_view requested) {
  if (requested.empty())
    return true;
  if (requested.ends_with('*'))
    return std::string_view(kAppearanceNamespace)
        .starts_with(requested.substr(0, requested.size() - 1));
  return requested == kAppearanceNamespace;
}

} // namespace

SettingsPortal::SettingsPortal(kwx::EventLoop &loop, sd_bus *bus)
    : bus_(bus), inotify_(inotify_init1(IN_NONBLOCK | IN_CLOEXEC)),
      debounce_(loop.timer([this] {
        refresh();
        watchSettings();
      })),
      refreshTimer_(loop.timer([this] {
        refresh();
        watchSettings();
        refreshTimer_->armAfter(kRefreshInterval);
      })) {
  if (inotify_)
    inotifySource_ = loop.watch(inotify_.get(), kwx::EventLoop::Readable,
                                [this](std::uint32_t) { settingsChanged(); });
  watchSettings();
  refresh();
  if (refreshTimer_)
    refreshTimer_->armAfter(kRefreshInterval);
}

SettingsPortal::~SettingsPortal() {
  inotifySource_.reset();
  sd_bus_slot_unref(registration_);
}

int SettingsPortal::registerObject() {
  static const sd_bus_vtable vtable[] = {
      SD_BUS_VTABLE_START(0),
      SD_BUS_METHOD_WITH_ARGS("Read", SD_BUS_ARGS("s", namespace, "s", key),
                              SD_BUS_RESULT("v", value), read,
                              SD_BUS_VTABLE_UNPRIVILEGED),
      SD_BUS_METHOD_WITH_ARGS("ReadAll", SD_BUS_ARGS("as", namespaces),
                              SD_BUS_RESULT("a{sa{sv}}", values), readAll,
                              SD_BUS_VTABLE_UNPRIVILEGED),
      SD_BUS_SIGNAL_WITH_ARGS("SettingChanged",
                              SD_BUS_ARGS("s", namespace, "s", key, "v", value),
                              0),
      SD_BUS_PROPERTY("version", "u", version, 0, SD_BUS_VTABLE_PROPERTY_CONST),
      SD_BUS_VTABLE_END};
  return sd_bus_add_object_vtable(bus_, &registration_, kDesktopPath,
                                  kSettingsInterface, vtable, this);
}

void SettingsPortal::watchSettings() {
  if (watch_ >= 0 || !inotify_)
    return;
  const auto directory = configFile().path().parent_path();
  watch_ = inotify_add_watch(inotify_.get(), directory.c_str(),
                             IN_CLOSE_WRITE | IN_MODIFY | IN_CREATE |
                                 IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO);
}

void SettingsPortal::settingsChanged() {
  alignas(inotify_event) std::array<char, 4096> buffer;
  bool relevant = false;
  for (;;) {
    const auto length = ::read(inotify_.get(), buffer.data(), buffer.size());
    if (length <= 0)
      break;
    for (ssize_t at = 0; at < length;) {
      const auto *event = reinterpret_cast<const inotify_event *>(&buffer[at]);
      // The directory went away: watchSettings() watches it again later.
      if (event->mask & IN_IGNORED)
        watch_ = -1;
      if (event->len && std::string_view(event->name) == "config.toml")
        relevant = true;
      at += static_cast<ssize_t>(sizeof(inotify_event) + event->len);
    }
  }
  if (relevant && debounce_)
    debounce_->armAfter(kDebounce);
}

void SettingsPortal::refresh() {
  const auto preferences = loadDesktopPreferences();
  const auto animations = preferences.find("animations");
  const bool motion = animations == preferences.end() ||
                      !animations->is_boolean() || animations->get<bool>();
  const std::map<std::string, std::uint32_t> next{
      {"color-scheme", appearanceIsDark(preferences) ? 1u : 2u},
      {"contrast", 0u},
      {"reduced-motion", motion ? 0u : 1u}};
  for (const auto &[key, value] : next) {
    const auto previous = values_.find(key);
    if (previous != values_.end() && previous->second == value)
      continue;
    sd_bus_emit_signal(bus_, kDesktopPath, kSettingsInterface, "SettingChanged",
                       "ssv", kAppearanceNamespace, key.c_str(), "u", value);
  }
  values_ = next;
}

int SettingsPortal::read(sd_bus_message *message, void *data, sd_bus_error *) {
  auto *self = static_cast<SettingsPortal *>(data);
  self->refresh();
  const char *nameSpace = nullptr;
  const char *key = nullptr;
  if (const int result = sd_bus_message_read(message, "ss", &nameSpace, &key);
      result < 0)
    return result;
  if (std::string_view(nameSpace) == kAppearanceNamespace)
    if (const auto found = self->values_.find(key);
        found != self->values_.end())
      return sd_bus_reply_method_return(message, "v", "u", found->second);
  return sd_bus_reply_method_errorf(message,
                                    "org.freedesktop.portal.Error.NotFound",
                                    "Unknown desktop setting.");
}

int SettingsPortal::readAll(sd_bus_message *message, void *data,
                            sd_bus_error *) {
  auto *self = static_cast<SettingsPortal *>(data);
  self->refresh();
  int result = sd_bus_message_enter_container(message, 'a', "s");
  if (result < 0)
    return result;
  // No namespaces asks for all of them.
  bool filtered = false;
  bool includeAppearance = false;
  const char *filter = nullptr;
  while ((result = sd_bus_message_read(message, "s", &filter)) > 0) {
    filtered = true;
    includeAppearance = includeAppearance || namespaceMatches(filter);
  }
  if (result < 0)
    return result;
  includeAppearance = includeAppearance || !filtered;

  sd_bus_message *reply = nullptr;
  result = sd_bus_message_new_method_return(message, &reply);
  if (result >= 0)
    result = sd_bus_message_open_container(reply, 'a', "{sa{sv}}");
  if (result >= 0 && includeAppearance) {
    result = sd_bus_message_open_container(reply, 'e', "sa{sv}");
    if (result >= 0)
      result = sd_bus_message_append(reply, "s", kAppearanceNamespace);
    if (result >= 0)
      result = sd_bus_message_open_container(reply, 'a', "{sv}");
    for (const auto &[key, value] : self->values_)
      if (result >= 0)
        result = sd_bus_message_append(reply, "{sv}", key.c_str(), "u", value);
    if (result >= 0)
      result = sd_bus_message_close_container(reply);
    if (result >= 0)
      result = sd_bus_message_close_container(reply);
  }
  if (result >= 0)
    result = sd_bus_message_close_container(reply);
  if (result >= 0)
    result = sd_bus_send(nullptr, reply, nullptr);
  sd_bus_message_unref(reply);
  return result;
}

int SettingsPortal::version(sd_bus *, const char *, const char *, const char *,
                            sd_bus_message *reply, void *, sd_bus_error *) {
  return sd_bus_message_append(reply, "u", 2u);
}

} // namespace LunaDash
