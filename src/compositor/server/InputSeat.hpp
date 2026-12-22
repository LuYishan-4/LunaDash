#pragma once

#include "compositor/server/CursorShake.hpp"
#include "compositor/server/InputDevices.hpp"

#include <krakenwx/wayland/output/Cursor.hpp>
#include <krakenwx/wayland/seat/CursorShape.hpp>
#include <krakenwx/wayland/seat/DataDevice.hpp>
#include <krakenwx/wayland/seat/PointerProtocols.hpp>
#include <krakenwx/wayland/seat/Seat.hpp>
#include <krakenwx/wayland/seat/SelectionProtocols.hpp>
#include <krakenwx/wayland/seat/TextInput.hpp>
#include <krakenwx/wayland/server/SurfaceTree.hpp>
#include <krakenwx/wayland/server/protocols/Idle.hpp>

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace LunaDash {

// seat0 on KrakenWX: the keyboard and the pointer with its cursor, sending
// input to the surface under the pointer and the one with keyboard focus,
// with what extends them: the clipboard and drag and drop, cursor shapes,
// relative motion and pointer constraints, idle notification, text input
// with an input method, and virtual keyboards. The compositor sees each key
// and button first and may keep it.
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

  // Opens the input devices; false, with `error` set, when they or the
  // seat's globals cannot be.
  bool start(std::string *error);
  // The keyboard layout and repeat, pointer settings and scroll speeds.
  void applyPreferences(const nlohmann::json &preferences);

  kwx::wayland::Seat &seat() { return *seat_; }
  kwx::wayland::IdleNotifier &idleNotifier() { return *idleNotifier_; }
  kwx::wayland::Cursor &cursor() { return cursor_; }
  InputDevices &devices() { return devices_; }

  // In layout coordinates.
  // The theme's size in layout units (XCURSOR_SIZE, else 24).
  int cursorSize() const { return cursorSize_; }
  double x() const { return cursor_.x(); }
  double y() const { return cursor_.y(); }
  // Moves the pointer there (inside the layout) and to what is under it.
  void warp(double x, double y);
  // The surface under (x, y), if any, with the point in its coordinates.
  kwx::wayland::Surface *surfaceAt(double x, double y, double *localX,
                                   double *localY) const;
  // Sends the pointer to what is under it now (something moved or went).
  void refocusPointer(std::uint32_t timeMs);
  // Gives `surface` the keyboard; while locked, only a lock surface.
  void focusKeyboard(kwx::wayland::Surface *surface);
  // While the session is locked only what is in `lock` gets input, and the
  // compositor's key and button filters and the input method get none;
  // nullptr unlocks.
  void setLock(const kwx::scene::Tree *lock);

  // The scene node showing `surface`, or nullptr.
  const kwx::scene::Node *nodeOf(const kwx::wayland::Surface &surface) const;
  // Keeps the pointer from clients: it shows the arrow over nothing.
  void clearPointerFocus();
  // A client holds the pointer while one of its surfaces has a button down.
  bool pointerGrabbed() const { return grabbed_ != nullptr; }
  // The button whose press started the client's hold; 0 without one.
  std::uint32_t grabButton() const { return grabbed_ ? grabButton_ : 0; }

  // The compositor sees input before clients do, except while locked.
  // A key: true for a press keeps it from them, with its release, which the
  // filter sees too. What it returns for a release does not matter.
  std::function<bool(const KeyPress &)> keyFilter;
  // A button, likewise.
  std::function<bool(std::uint32_t button, bool pressed)> buttonFilter;
  // The pointer moved, or what is under it did: true when the compositor
  // has it, and no surface gets the motion.
  std::function<bool(std::uint32_t timeMs)> motionFilter;
  // A scroll, with the speed it would be sent with: true keeps it from
  // clients.
  std::function<bool(const InputDevices::Scroll &, double speed)> scrollFilter;

private:
  void key(std::uint32_t timeMs, std::uint32_t key, bool pressed);
  // A Ctrl+Alt+Fn keysym switches to that virtual terminal (DRM only).
  bool switchVt(const std::vector<std::uint32_t> &keysyms);
  void addVirtualKeyboard(kwx::wayland::VirtualKeyboard &keyboard);
  // The devices' capabilities, and a keyboard while a virtual one exists.
  void updateCapabilities();
  void virtualKey(kwx::wayland::VirtualKeyboard &keyboard, std::uint32_t timeMs,
                  std::uint32_t key, bool pressed);
  void activity();
  // Whether `node` is shown while locked.
  bool unlocked(const kwx::scene::Node &node) const;
  void placeInputPopups();
  // The constraint of the surface under the pointer, active while the
  // pointer is in its region.
  void updateConstraint();
  static bool inRegion(const kwx::wayland::PointerConstraint &constraint,
                       double localX, double localY);
  void startDrag(kwx::wayland::Drag &drag);
  void dragMotion(std::uint32_t timeMs);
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
  // Drag icons and input method popups, under the cursor.
  kwx::scene::Tree dragIcon_;
  kwx::scene::Tree inputPopups_;
  kwx::wayland::Cursor cursor_;
  int cursorSize_ = 24;
  std::unique_ptr<kwx::wayland::DataDeviceManager> dataDevices_;
  std::unique_ptr<kwx::wayland::PrimarySelectionManager> primarySelection_;
  std::unique_ptr<kwx::wayland::DataControlManager> dataControl_;
  std::unique_ptr<kwx::wayland::CursorShapeManager> cursorShapes_;
  std::unique_ptr<kwx::wayland::RelativePointerManager> relativePointers_;
  std::unique_ptr<kwx::wayland::PointerConstraints> constraints_;
  std::unique_ptr<kwx::wayland::IdleNotifier> idleNotifier_;
  std::unique_ptr<kwx::wayland::IdleInhibitManager> idleInhibitors_;
  std::unique_ptr<kwx::wayland::TextInputManager> textInputs_;
  std::unique_ptr<kwx::wayland::InputMethodManager> inputMethods_;
  std::unique_ptr<kwx::wayland::VirtualKeyboardManager> virtualKeyboards_;
  int virtualKeyboardCount_ = 0;
  std::unique_ptr<kwx::wayland::TextInputRelay> textRelay_;
  InputDevices devices_;
  CursorShake shake_;
  double mouseScroll_ = 1.0;
  double touchpadScroll_ = 1.0;
  std::uint32_t leds_ = 0;
  // The keyboard preferences were applied once: Num Lock was switched on.
  bool keyboardConfigured_ = false;
  // Keys and buttons the compositor kept.
  std::set<std::uint32_t> keptKeys_;
  std::set<std::uint32_t> keptButtons_;
  // Buttons held down on clients: the pointer stays with the surface pressed
  // until the last is released.
  std::set<std::uint32_t> pressed_;
  kwx::wayland::Surface *grabbed_ = nullptr;
  std::uint32_t grabButton_ = 0;
  // Where the pointer's surface was, in layout coordinates, when the pointer
  // last went to it.
  double originX_ = 0;
  double originY_ = 0;
  bool placed_ = false;
  const kwx::scene::Tree *lock_ = nullptr;
  kwx::wayland::PointerConstraint *constraint_ = nullptr;
  kwx::Signal<>::Connection constraintDestroying_;
  kwx::wayland::Drag *drag_ = nullptr;
  std::unique_ptr<kwx::wayland::SurfaceTree> dragIconTree_;
  kwx::Signal<>::Connection dragEnded_;
  struct InputPopup {
    kwx::wayland::InputPopup *popup;
    std::unique_ptr<kwx::wayland::SurfaceTree> tree;
    kwx::Signal<>::Connection committed;
    kwx::Signal<>::Connection destroying;
  };
  std::vector<std::unique_ptr<InputPopup>> popups_;
  // What goes when an inhibitor or a virtual keyboard does.
  std::map<const void *, std::vector<std::shared_ptr<void>>> watched_;
  template <typename Connection>
  void watch(const void *object, Connection connection) {
    watched_[object].push_back(
        std::make_shared<Connection>(std::move(connection)));
  }
  kwx::Signal<>::Connection grabbedDestroying_;
  std::vector<std::shared_ptr<void>> connections_;
  template <typename Connection> void keep(Connection connection) {
    connections_.push_back(std::make_shared<Connection>(std::move(connection)));
  }
};

} // namespace LunaDash
