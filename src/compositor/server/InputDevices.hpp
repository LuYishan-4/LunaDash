#pragma once

#include "compositor/server/DisplayServer.hpp"

#include "krakenwx/wayland/input/Input.hpp"
#include "krakenwx/wayland/seat/Seat.hpp"

#include <nlohmann/json.hpp>

#include <memory>
#include <string>
#include <vector>

namespace LunaDash {

// Where input comes from: libinput on the seat of a session on real
// hardware, or the host of a nested one. Devices take the desktop
// preferences; what the compositor handles comes out of the signals, with
// times in milliseconds, evdev codes and positions in layout coordinates.
class InputDevices {
public:
  struct Scroll {
    std::uint32_t timeMs;
    kwx::wayland::Seat::Axis axis;
    double value;
    // Wheel steps in 120ths; 0 for smooth scrolling.
    std::int32_t discrete120;
    kwx::wayland::Seat::AxisSource source;
    // Kinetic scrolling ends.
    bool stop;
    // From a touchpad, which scrolls at its own speed.
    bool touchpad;
  };

  explicit InputDevices(DisplayServer &server);
  InputDevices(const InputDevices &) = delete;
  InputDevices &operator=(const InputDevices &) = delete;

  // Opens the devices there are and watches for more; false, with `error`
  // set, when libinput cannot start.
  bool start(std::string *error);
  // Pointer settings for every device (and those that come later).
  void applyPreferences(const nlohmann::json &preferences);
  // Num, Caps and Scroll Lock lights of every keyboard.
  void setLeds(std::uint32_t leds);
  // What the seat can offer clients: kwx::wayland::Seat capability bits.
  std::uint32_t capabilities() const;
  // The keyboards and the number of pointers, for `lunadashctl debug`; a
  // nested session's are the host's, one of each.
  nlohmann::json describe() const;

  // A device came or went.
  kwx::Signal<> devicesChanged;
  kwx::Signal<std::uint32_t, std::uint32_t, bool> key; // time, key, pressed
  // time, dx, dy, unaccelerated dx, dy
  kwx::Signal<std::uint32_t, double, double, double, double> pointerMotion;
  // time, x, y: the pointer is there.
  kwx::Signal<std::uint32_t, double, double> pointerWarp;
  kwx::Signal<std::uint32_t, std::uint32_t, bool> pointerButton;
  kwx::Signal<const Scroll &> pointerScroll;
  kwx::Signal<> pointerFrame;

private:
  void addDevice(kwx::wayland::InputDevice &device);
  void connectLibinput();
  void connectNested(kwx::wayland::NestedInput &input);

  DisplayServer &server_;
  std::unique_ptr<kwx::wayland::Input> libinput_;
  nlohmann::json preferences_ = nlohmann::json::object();
  std::uint32_t leds_ = 0;
  // The host window the pointer is over.
  const kwx::wayland::Output *nestedFocus_ = nullptr;
  // Connections to signals of every kind; they disconnect when dropped.
  std::vector<std::shared_ptr<void>> connections_;
  template <typename Connection> void keep(Connection connection) {
    connections_.push_back(std::make_shared<Connection>(std::move(connection)));
  }
};

} // namespace LunaDash
