#pragma once

#include "compositor/server/CursorShake.hpp"
#include "compositor/server/InputDevices.hpp"

#include "krakenwx/wayland/output/Cursor.hpp"
#include "krakenwx/wayland/seat/Seat.hpp"

#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace LunaDash {

// seat0 on KrakenWX: the keyboard and the pointer with its cursor, sending
// input to the surface under the pointer and the one with keyboard focus.
// The compositor sees each key and button first and may keep it.
class InputSeat {
public:
  struct KeyPress {
    std::uint32_t timeMs;
    // evdev code.
    std::uint32_t key;
    bool pressed;
    // What the key produces with the modifiers as they were before it.
    std::vector<std::uint32_t> keysyms;
    // kwx::wayland::Keyboard::Modifier bits held, the key not counted.
    std::uint32_t modifiers;
  };

  explicit InputSeat(DisplayServer &server);
  ~InputSeat();
  InputSeat(const InputSeat &) = delete;
  InputSeat &operator=(const InputSeat &) = delete;

  // Opens the input devices; false, with `error` set, when they cannot be.
  bool start(std::string *error);
  // The keyboard layout and repeat, pointer settings and scroll speeds.
  void applyPreferences(const nlohmann::json &preferences);

  kwx::wayland::Seat &seat() { return *seat_; }
  kwx::wayland::Cursor &cursor() { return cursor_; }
  InputDevices &devices() { return devices_; }

  // In layout coordinates.
  double x() const { return cursor_.x(); }
  double y() const { return cursor_.y(); }
  // Moves the pointer there (inside the layout) and to what is under it.
  void warp(double x, double y);
  // The surface under (x, y), if any, with the point in its coordinates.
  kwx::wayland::Surface *surfaceAt(double x, double y, double *localX,
                                   double *localY) const;
  // Sends the pointer to what is under it now (something moved or went).
  void refocusPointer(std::uint32_t timeMs);
  void focusKeyboard(kwx::wayland::Surface *surface);

  // A key before clients see it; true keeps it from them (its release too).
  std::function<bool(const KeyPress &)> keyFilter;
  // A button before clients see it; true keeps it from them (its release
  // too).
  std::function<bool(std::uint32_t button, bool pressed)> buttonFilter;

private:
  void key(std::uint32_t timeMs, std::uint32_t key, bool pressed);
  void moveBy(std::uint32_t timeMs, double dx, double dy);
  void moveTo(std::uint32_t timeMs, double x, double y);
  void button(std::uint32_t timeMs, std::uint32_t button, bool pressed);
  void scroll(const InputDevices::Scroll &scroll);
  // The point inside the layout nearest (x, y).
  std::pair<double, double> confine(double x, double y) const;
  void setPointerFocus(kwx::wayland::Surface *surface, double localX,
                       double localY);
  void stepShake();

  DisplayServer &server_;
  std::unique_ptr<kwx::wayland::Seat> seat_;
  kwx::wayland::Cursor cursor_;
  InputDevices devices_;
  CursorShake shake_;
  double mouseScroll_ = 1.0;
  double touchpadScroll_ = 1.0;
  std::uint32_t leds_ = 0;
  // Keys and buttons the compositor kept.
  std::set<std::uint32_t> keptKeys_;
  std::set<std::uint32_t> keptButtons_;
  // Buttons held down on clients: the pointer stays with the surface pressed
  // until the last is released.
  std::set<std::uint32_t> pressed_;
  kwx::wayland::Surface *grabbed_ = nullptr;
  // Where the pointer's surface was, in layout coordinates, when the pointer
  // last went to it.
  double originX_ = 0;
  double originY_ = 0;
  bool placed_ = false;
  kwx::Signal<>::Connection grabbedDestroying_;
  std::vector<std::shared_ptr<void>> connections_;
  template <typename Connection> void keep(Connection connection) {
    connections_.push_back(std::make_shared<Connection>(std::move(connection)));
  }
};

} // namespace LunaDash
