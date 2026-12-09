#pragma once

#include "compositor/server/DisplayServer.hpp"

#include "krakenwx/wayland/xwayland/XWayland.hpp"

#include <map>
#include <memory>
#include <string>
#include <vector>

#include <sys/types.h>

namespace LunaDash {

class InputSeat;

struct XWaylandSnapshot {
  static constexpr const char *mode = "rootless-lazy-xwm";
  bool available = false;
  bool running = false;
  bool selectionBridge = false;
  std::string display;
  std::string error;
};

// The X display for X11 applications: a rootless Xwayland started when the
// first X client connects, sharing the seat's clipboard, with the theme's
// arrow on its root window.
class X11Display {
public:
  // `environment`: what launched X11 applications start from. Without
  // Xwayland installed, an X11Display that says why.
  static std::unique_ptr<X11Display>
  create(DisplayServer &server, InputSeat &input,
         std::map<std::string, std::string> environment,
         kwx::wayland::XWaylandOptions options = {.lazy = true});
  ~X11Display();
  X11Display(const X11Display &) = delete;
  X11Display &operator=(const X11Display &) = delete;

  XWaylandSnapshot snapshot() const;
  // Points DISPLAY at this display, or removes it without one; XAUTHORITY
  // goes either way.
  void applyEnvironment(std::map<std::string, std::string> &environment) const;
  // Starts `command` as an X11 application.
  bool launch(const std::vector<std::string> &command, std::string *error);

  // nullptr without Xwayland.
  kwx::wayland::XWayland *xwayland() const { return xwayland_.get(); }

private:
  X11Display(std::map<std::string, std::string> environment)
      : environment_(std::move(environment)) {}
  // Collects exited X11 applications.
  void reapClients();

  std::map<std::string, std::string> environment_;
  std::unique_ptr<kwx::wayland::XWayland> xwayland_;
  std::unique_ptr<kwx::EventLoop::Timer> reaper_;
  std::vector<pid_t> clients_;
  std::string error_;
  bool ready_ = false;
  kwx::Signal<>::Connection readyConnection_;
};

// Replaces DISPLAY/XAUTHORITY in a client environment with the X display's
// values, or removes them without one.
void applyXWaylandEnvironment(std::map<std::string, std::string> &environment,
                              const X11Display *display);

} // namespace LunaDash
