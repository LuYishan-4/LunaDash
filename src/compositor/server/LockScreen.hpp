#pragma once

#include "compositor/server/DisplayServer.hpp"
#include "compositor/server/InputSeat.hpp"

#include "krakenwx/wayland/server/SurfaceTree.hpp"
#include "krakenwx/wayland/server/protocols/SessionLock.hpp"

#include <memory>
#include <vector>

namespace LunaDash {

// ext-session-lock: a locker covers every output (black where it shows no
// surface of its own) and alone gets input until it unlocks. A locker that
// dies without unlocking leaves the session locked and blank, for another
// to take over.
class LockScreen {
public:
  // nullptr when the global cannot be made.
  static std::unique_ptr<LockScreen> create(DisplayServer &server,
                                            InputSeat &input);
  ~LockScreen();
  LockScreen(const LockScreen &) = delete;
  LockScreen &operator=(const LockScreen &) = delete;

  bool locked() const { return locked_; }
  // The session was locked, or unlocked.
  kwx::Signal<bool> changed;

private:
  struct Surface;
  LockScreen(DisplayServer &server, InputSeat &input,
             std::unique_ptr<kwx::wayland::SessionLockManager> manager);
  void take(kwx::wayland::SessionLock &lock);
  void drop();
  void add(kwx::wayland::SessionLockSurface &surface);
  void place(Surface &surface);
  void layoutBlanks();
  // The first mapped lock surface gets the keyboard.
  void focusFirst();

  DisplayServer &server_;
  InputSeat &input_;
  std::unique_ptr<kwx::wayland::SessionLockManager> manager_;
  kwx::wayland::SessionLock *lock_ = nullptr;
  bool locked_ = false;
  std::vector<std::unique_ptr<kwx::scene::RectNode>> blanks_;
  std::vector<std::unique_ptr<Surface>> surfaces_;
  kwx::Signal<kwx::wayland::SessionLock &>::Connection newLock_;
  kwx::Signal<kwx::wayland::SessionLockSurface &>::Connection newSurface_;
  kwx::Signal<>::Connection unlocked_;
  kwx::Signal<>::Connection lockDestroying_;
  kwx::Signal<>::Connection layoutChanged_;
};

} // namespace LunaDash
