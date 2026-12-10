#include "compositor/server/InputDevices.hpp"

#include "compositor/server/InputPreferences.hpp"

namespace LunaDash {

using kwx::wayland::InputDevice;
using kwx::wayland::Seat;

InputDevices::InputDevices(DisplayServer &server) : server_(server) {}

bool InputDevices::start(std::string *error) {
  if (kwx::wayland::NestedInput *nested = server_.nestedInput()) {
    connectNested(*nested);
    return true;
  }
  kwx::wayland::Session *session = server_.session();
  if (!session)
    return true; // Headless: no devices.
  libinput_ = kwx::wayland::Input::create(server_.loop(), *session);
  if (!libinput_) {
    *error = "libinput could not start on the seat.";
    return false;
  }
  connectLibinput();
  if (!libinput_->start()) {
    *error = "libinput could not open the seat's devices.";
    return false;
  }
  return true;
}

void InputDevices::connectLibinput() {
  kwx::wayland::Input &input = *libinput_;
  keep(input.deviceAdded.connect([this](InputDevice &device) {
    addDevice(device);
    devicesChanged.emit();
  }));
  keep(input.deviceRemoved.connect(
      [this](InputDevice &) { devicesChanged.emit(); }));
  keep(input.key.connect([this](const kwx::wayland::KeyEvent &event) {
    key.emit(event.ms(), event.key, event.pressed);
  }));
  keep(input.pointerMotion.connect(
      [this](const kwx::wayland::PointerMotionEvent &event) {
        pointerMotion.emit(event.ms(), event.dx, event.dy,
                           event.unacceleratedDx, event.unacceleratedDy);
      }));
  keep(input.pointerAbsolute.connect(
      [this](const kwx::wayland::PointerAbsoluteEvent &event) {
        // Across the whole layout, as tablets and virtual machines mean it.
        const Rect box = server_.layoutBox();
        pointerWarp.emit(event.ms(), box.x() + event.x * box.width(),
                         box.y() + event.y * box.height());
      }));
  keep(input.pointerButton.connect(
      [this](const kwx::wayland::PointerButtonEvent &event) {
        pointerButton.emit(event.ms(), event.button, event.pressed);
      }));
  keep(input.pointerScroll.connect(
      [this](const kwx::wayland::PointerScrollEvent &event) {
        using Source = kwx::wayland::ScrollSource;
        pointerScroll.emit(
            {event.ms(),
             event.vertical ? Seat::Axis::Vertical : Seat::Axis::Horizontal,
             event.value, static_cast<std::int32_t>(event.value120),
             event.source == Source::Wheel    ? Seat::AxisSource::Wheel
             : event.source == Source::Finger ? Seat::AxisSource::Finger
                                              : Seat::AxisSource::Continuous,
             event.stop, event.device.touchpad()});
      }));
  keep(input.pointerFrame.connect(
      [this](InputDevice &) { pointerFrame.emit(); }));
}

void InputDevices::connectNested(kwx::wayland::NestedInput &input) {
  // The host's keymap and modifiers are its own: LunaDash keeps its layout
  // and follows the keys.
  keep(input.key.connect(
      [this](std::uint32_t time, std::uint32_t code, bool pressed) {
        key.emit(time, code, pressed);
      }));
  keep(input.pointerFocus.connect(
      [this](kwx::wayland::Output *output) { nestedFocus_ = output; }));
  keep(input.pointerMotion.connect(
      [this](std::uint32_t time, double x, double y) {
        const DisplayServer::Output *output =
            nestedFocus_ ? server_.outputFor(*nestedFocus_) : nullptr;
        if (!output)
          return;
        const Rect area = output->area();
        const double scale = output->config().scale;
        pointerWarp.emit(time, area.x() + x / scale, area.y() + y / scale);
      }));
  keep(input.pointerButton.connect(
      [this](std::uint32_t time, std::uint32_t button, bool pressed) {
        pointerButton.emit(time, button, pressed);
      }));
  keep(input.pointerScroll.connect([this](std::uint32_t time, bool vertical,
                                          double value,
                                          std::int32_t discrete120) {
    pointerScroll.emit(
        {time, vertical ? Seat::Axis::Vertical : Seat::Axis::Horizontal, value,
         discrete120,
         discrete120 ? Seat::AxisSource::Wheel : Seat::AxisSource::Finger,
         false, false});
  }));
  keep(input.pointerFrame.connect([this] { pointerFrame.emit(); }));
}

void InputDevices::addDevice(InputDevice &device) {
  if (device.has(InputDevice::Pointer))
    device.configure(pointerPreferences(device, preferences_));
  if (device.has(InputDevice::Keyboard))
    device.setLeds(leds_);
}

void InputDevices::applyPreferences(const nlohmann::json &preferences) {
  preferences_ = preferences;
  if (!libinput_)
    return;
  for (const auto &device : libinput_->devices())
    if (device->has(InputDevice::Pointer))
      device->configure(pointerPreferences(*device, preferences_));
}

void InputDevices::setLeds(std::uint32_t leds) {
  leds_ = leds;
  if (!libinput_)
    return;
  for (const auto &device : libinput_->devices())
    if (device->has(InputDevice::Keyboard))
      device->setLeds(leds);
}

nlohmann::json InputDevices::describe() const {
  auto keyboards = nlohmann::json::array();
  int pointers = 0;
  if (!libinput_) {
    if (server_.nestedInput()) {
      keyboards.push_back({{"name", "host keyboard"}, {"virtual", true}});
      pointers = 1;
    }
  } else {
    for (const auto &device : libinput_->devices()) {
      if (device->has(InputDevice::Keyboard))
        keyboards.push_back({{"name", device->name()}, {"virtual", false}});
      if (device->has(InputDevice::Pointer))
        ++pointers;
    }
  }
  return {{"keyboards", std::move(keyboards)}, {"pointerDevices", pointers}};
}

std::uint32_t InputDevices::capabilities() const {
  // A nested session always has the host's keyboard and pointer.
  if (!libinput_)
    return server_.nestedInput() ? Seat::Pointer | Seat::KeyboardCap : 0;
  std::uint32_t capabilities = 0;
  for (const auto &device : libinput_->devices()) {
    if (device->has(InputDevice::Keyboard))
      capabilities |= Seat::KeyboardCap;
    if (device->has(InputDevice::Pointer))
      capabilities |= Seat::Pointer;
    if (device->has(InputDevice::Touch))
      capabilities |= Seat::Touch;
  }
  return capabilities;
}

} // namespace LunaDash
