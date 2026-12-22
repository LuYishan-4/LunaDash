#pragma once

#include <string>

typedef struct sd_bus sd_bus;
typedef struct sd_bus_error sd_bus_error;
typedef struct sd_bus_message sd_bus_message;
typedef struct sd_bus_slot sd_bus_slot;

namespace LunaDash {

// The login keyring through the Secret Service (gnome-keyring, KWallet). A
// login that did not unlock it (auto-login, a greeter without the PAM module)
// leaves it locked, and the first application needing a secret would ask for
// the password. unlock() asks right away instead, once at session start.
class LoginKeyring final {
public:
  // `bus` is the session bus, or nullptr when there is none.
  explicit LoginKeyring(sd_bus *bus);
  // Cancels a request still in flight.
  ~LoginKeyring();
  LoginKeyring(const LoginKeyring &) = delete;
  LoginKeyring &operator=(const LoginKeyring &) = delete;

  // When the default collection is locked, asks the Secret Service to unlock
  // it: its own prompt asks for the password. Nothing happens when it is
  // unlocked already, when there is none yet, or when no Secret Service runs.
  void unlock();

private:
  struct Steps;
  // Each step's reply starts the next call, or ends the request.
  void call(const char *path, const char *interface, const char *method,
            int (*done)(sd_bus_message *, void *, sd_bus_error *),
            const char *types, ...);

  sd_bus *bus_;
  std::string collection_;
  // The call in flight.
  sd_bus_slot *pending_ = nullptr;
};

} // namespace LunaDash
