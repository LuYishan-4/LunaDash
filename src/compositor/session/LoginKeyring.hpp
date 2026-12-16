#pragma once

typedef struct _GCancellable GCancellable;

namespace LunaDash {

// The login keyring through the Secret Service (gnome-keyring, KWallet). A
// login that did not unlock it (auto-login, a greeter without the PAM module)
// leaves it locked, and the first application needing a secret would ask for
// the password. unlock() asks right away instead, once at session start.
class LoginKeyring final {
public:
  LoginKeyring();
  // Cancels a request still in flight.
  ~LoginKeyring();
  LoginKeyring(const LoginKeyring &) = delete;
  LoginKeyring &operator=(const LoginKeyring &) = delete;

  // When the default collection is locked, asks the Secret Service to unlock
  // it: its own prompt asks for the password. Nothing happens when it is
  // unlocked already, when there is none yet, or when no Secret Service runs.
  void unlock();

private:
  GCancellable *cancellable_;
};

} // namespace LunaDash
