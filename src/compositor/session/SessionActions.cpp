#include "compositor/session/SessionActions.hpp"

#include <systemd/sd-bus.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <utility>

namespace LunaDash {
namespace {
constexpr char service[] = "org.freedesktop.login1";
constexpr char path[] = "/org/freedesktop/login1";
constexpr char interface[] = "org.freedesktop.login1.Manager";
constexpr std::array<std::string_view, 3> actions = {"suspend", "reboot",
                                                    "poweroff"};

constexpr std::uint64_t timeoutUsec = 3'000'000;

using Bus = std::unique_ptr<sd_bus, decltype(&sd_bus_flush_close_unref)>;
using Message =
    std::unique_ptr<sd_bus_message, decltype(&sd_bus_message_unref)>;

std::string errorText(int result, const sd_bus_error &error) {
  if (error.message)
    return error.message;
  return std::string("The system D-Bus request failed: ") +
         std::strerror(-result);
}

Bus systemBus(std::string *errorMessage) {
  sd_bus *bus = nullptr;
  const int result = sd_bus_open_system(&bus);
  if (result < 0 && errorMessage)
    *errorMessage = std::string("Could not connect to the system D-Bus: ") +
                    std::strerror(-result);
  return Bus(result < 0 ? nullptr : bus, &sd_bus_flush_close_unref);
}

// Calls `method` with `boolean` as its argument, or with none when it is
// unset.
Message call(sd_bus *bus, const char *method, std::optional<bool> boolean,
             std::string *errorMessage) {
  sd_bus_message *request = nullptr;
  int result = sd_bus_message_new_method_call(bus, &request, service, path,
                                              interface, method);
  if (result >= 0 && boolean)
    result = sd_bus_message_append(request, "b", int(*boolean));
  sd_bus_error error = SD_BUS_ERROR_NULL;
  sd_bus_message *reply = nullptr;
  if (result >= 0)
    result = sd_bus_call(bus, request, timeoutUsec, &error, &reply);
  sd_bus_message_unref(request);
  if (result < 0 && errorMessage)
    *errorMessage = errorText(result, error);
  sd_bus_error_free(&error);
  return Message(result < 0 ? nullptr : reply, &sd_bus_message_unref);
}

const char *dbusMethod(std::string_view action) {
  if (action == "suspend")
    return "Suspend";
  if (action == "reboot")
    return "Reboot";
  if (action == "poweroff")
    return "PowerOff";
  return nullptr;
}

} // namespace

bool isValidSessionAction(std::string_view action) {
  return action == "suspend" || action == "reboot" || action == "poweroff";
}

SessionActions::SessionActions() {
  refreshAvailability();
}

void SessionActions::refreshAvailability() {
  availability_.clear();
  for (const auto action : actions)
    availability_.emplace(action, false);
  availabilityError_.clear();

  auto connection = systemBus(&availabilityError_);
  if (!connection)
    return;

  for (const auto action : actions) {
    const std::string method = "Can" + std::string(dbusMethod(action));
    std::string error;
    auto reply = call(connection.get(), method.c_str(), std::nullopt, &error);
    const char *permission = nullptr;
    if (reply && sd_bus_message_read(reply.get(), "s", &permission) < 0)
      error = "The system D-Bus replied with something else.";
    if (!permission) {
      if (availabilityError_.empty())
        availabilityError_ = std::move(error);
      continue;
    }
    availability_[std::string(action)] =
        std::string_view(permission) == "yes" ||
        std::string_view(permission) == "challenge";
  }
}

SessionActionSnapshot SessionActions::snapshot() const {
  return {availability_, availabilityError_};
}

bool SessionActions::execute(std::string_view action, std::string *error) {
  if (!isValidSessionAction(action)) {
    if (error)
      *error = "Invalid session action.";
    return false;
  }
  const auto available = availability_.find(std::string(action));
  if (available == availability_.end() || !available->second) {
    if (error)
      *error = availabilityError_.empty()
                   ? "This session action is unavailable."
                   : availabilityError_;
    return false;
  }

  std::string failure;
  auto connection = systemBus(&failure);
  if (connection) {
    auto reply = call(connection.get(), dbusMethod(action), true, &failure);
    if (reply)
      return true;
  }

  if (error)
    *error = failure.empty() ? "The session action failed." : failure;
  refreshAvailability();
  return false;
}

} // namespace LunaDash
