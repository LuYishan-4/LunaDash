#include "compositor/session/LoginKeyring.hpp"

#include "core/log/Log.hpp"

#include <systemd/sd-bus.h>

#include <cstdarg>
#include <cstdint>
#include <string_view>

namespace LunaDash {
namespace {

constexpr const char *kService = "org.freedesktop.secrets";
constexpr const char *kServicePath = "/org/freedesktop/secrets";
constexpr const char *kServiceInterface = "org.freedesktop.Secret.Service";
constexpr const char *kCollectionInterface =
    "org.freedesktop.Secret.Collection";
constexpr const char *kPromptInterface = "org.freedesktop.Secret.Prompt";
// Activating gnome-keyring can take a while on a cold start.
constexpr std::uint64_t kTimeoutUsec = 30'000'000;

// False, and the request is over, when the call failed.
bool succeeded(sd_bus_message *reply, const char *step) {
  if (!sd_bus_message_is_method_error(reply, nullptr))
    return true;
  const sd_bus_error *error = sd_bus_message_get_error(reply);
  logInfo("Login keyring: %s: %s", step,
          error && error->message ? error->message : "failed");
  return false;
}

} // namespace

struct LoginKeyring::Steps {
  static int prompted(sd_bus_message *reply, void *, sd_bus_error *) {
    if (succeeded(reply, "prompt"))
      logInfo("Login keyring: asking for its password.");
    return 0;
  }

  static int unlocked(sd_bus_message *reply, void *data, sd_bus_error *) {
    auto *keyring = static_cast<LoginKeyring *>(data);
    const char *prompt = nullptr;
    if (!succeeded(reply, "unlock") || sd_bus_message_skip(reply, "ao") < 0 ||
        sd_bus_message_read(reply, "o", &prompt) < 0)
      return 0;
    // "/" means it opened without asking.
    if (std::string_view(prompt) != "/")
      keyring->call(prompt, kPromptInterface, "Prompt", prompted, "s", "");
    return 0;
  }

  static int lockedRead(sd_bus_message *reply, void *data, sd_bus_error *) {
    auto *keyring = static_cast<LoginKeyring *>(data);
    int locked = 0;
    if (!succeeded(reply, "state") ||
        sd_bus_message_read(reply, "v", "b", &locked) < 0 || !locked)
      return 0;
    keyring->call(kServicePath, kServiceInterface, "Unlock", unlocked, "ao", 1,
                  keyring->collection_.c_str());
    return 0;
  }

  static int aliasRead(sd_bus_message *reply, void *data, sd_bus_error *) {
    auto *keyring = static_cast<LoginKeyring *>(data);
    const char *path = nullptr;
    if (!succeeded(reply, "default collection") ||
        sd_bus_message_read(reply, "o", &path) < 0)
      return 0;
    // "/": no keyring yet. Its first user creates one, choosing a password.
    if (std::string_view(path) == "/")
      return 0;
    keyring->collection_ = path;
    keyring->call(keyring->collection_.c_str(),
                  "org.freedesktop.DBus.Properties", "Get", lockedRead, "ss",
                  kCollectionInterface, "Locked");
    return 0;
  }
};

LoginKeyring::LoginKeyring(sd_bus *bus) : bus_(sd_bus_ref(bus)) {}

LoginKeyring::~LoginKeyring() {
  sd_bus_slot_unref(pending_);
  sd_bus_unref(bus_);
}

void LoginKeyring::unlock() {
  if (!bus_) {
    logInfo("Login keyring: no session bus.");
    return;
  }
  call(kServicePath, kServiceInterface, "ReadAlias", Steps::aliasRead, "s",
       "default");
}

void LoginKeyring::call(const char *path, const char *interface,
                        const char *method,
                        int (*done)(sd_bus_message *, void *, sd_bus_error *),
                        const char *types, ...) {
  pending_ = sd_bus_slot_unref(pending_);
  sd_bus_message *message = nullptr;
  int result = sd_bus_message_new_method_call(bus_, &message, kService, path,
                                              interface, method);
  if (result >= 0) {
    va_list arguments;
    va_start(arguments, types);
    result = sd_bus_message_appendv(message, types, arguments);
    va_end(arguments);
  }
  if (result >= 0)
    result =
        sd_bus_call_async(bus_, &pending_, message, done, this, kTimeoutUsec);
  sd_bus_message_unref(message);
  if (result < 0)
    logInfo("Login keyring: %s: could not call it.", method);
}

} // namespace LunaDash
