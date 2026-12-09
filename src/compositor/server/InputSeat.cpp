#include "compositor/server/InputSeat.hpp"

#include "compositor/server/InputPreferences.hpp"
#include "config/desktop/PreferenceKeys.hpp"
#include "core/filesystem/FileIo.hpp"
#include "core/log/Log.hpp"

#include <algorithm>
#include <cmath>

namespace LunaDash {

using kwx::wayland::Surface;

InputSeat::InputSeat(DisplayServer &server)
    : server_(server),
      seat_(kwx::wayland::Seat::create(server.display(), "seat0")),
      cursor_(server.loop(), server.scene(), server.device()),
      devices_(server) {
  const int size = environmentInt("XCURSOR_SIZE");
  cursor_.setTheme("", size > 0 ? size : 24);
  for (const auto &output : server.outputs())
    cursor_.addOutput(output->output(), output->shown().sceneOutput());
  keep(server.outputAdded.connect([this](DisplayServer::Output &output) {
    cursor_.addOutput(output.output(), output.shown().sceneOutput());
  }));
  keep(server.layoutChanged.connect([this] {
    cursor_.outputsChanged();
    // The first output: the pointer starts in its middle; later, a pointer
    // left outside the layout comes back in.
    const Rect box = server_.layoutBox();
    if (box.isEmpty())
      return;
    if (!placed_) {
      placed_ = true;
      const Rect area = server_.primaryOutput()->area();
      cursor_.showNamed("default");
      warp(area.x() + area.width() / 2.0, area.y() + area.height() / 2.0);
      return;
    }
    warp(x(), y());
  }));
  keep(server.beforePaint.connect(
      [this](DisplayServer::Output &, kwx::anim::Time) { stepShake(); }));

  keep(
      devices_.key.connect([this](std::uint32_t time, std::uint32_t code,
                                  bool pressed) { key(time, code, pressed); }));
  keep(devices_.pointerMotion.connect(
      [this](std::uint32_t time, double dx, double dy, double, double) {
        moveBy(time, dx, dy);
      }));
  keep(devices_.pointerWarp.connect(
      [this](std::uint32_t time, double x, double y) { moveTo(time, x, y); }));
  keep(devices_.pointerButton.connect(
      [this](std::uint32_t time, std::uint32_t code, bool pressed) {
        button(time, code, pressed);
      }));
  keep(devices_.pointerScroll.connect(
      [this](const InputDevices::Scroll &event) { scroll(event); }));
  keep(devices_.pointerFrame.connect([this] { seat_->sendPointerFrame(); }));
  keep(devices_.devicesChanged.connect(
      [this] { seat_->setCapabilities(devices_.capabilities()); }));

  keep(seat_->requestCursor.connect(
      [this](const kwx::wayland::Seat::CursorRequest &request) {
        // Only the client the pointer is over sets the cursor.
        const Surface *focus = seat_->pointerFocus();
        if (!focus || focus->client() != request.client)
          return;
        if (request.surface)
          cursor_.showSurface(*request.surface, request.hotspotX,
                              request.hotspotY);
        else
          cursor_.hide();
      }));
}

InputSeat::~InputSeat() = default;

bool InputSeat::start(std::string *error) {
  if (!devices_.start(error))
    return false;
  seat_->setCapabilities(devices_.capabilities());
  return true;
}

void InputSeat::applyPreferences(const nlohmann::json &preferences) {
  std::string error;
  if (!applyKeyboardPreferences(*seat_, preferences, &error))
    logWarning("LunaDash keyboard: %s", error.c_str());
  leds_ = seat_->keyboard().leds();
  devices_.setLeds(leds_);
  devices_.applyPreferences(preferences);
  mouseScroll_ =
      preferenceValue(preferences, Preference::mouseScrollSpeed) / 100.0;
  touchpadScroll_ =
      preferenceValue(preferences, Preference::touchpadScrollSpeed) / 100.0;
}

void InputSeat::key(std::uint32_t timeMs, std::uint32_t code, bool pressed) {
  kwx::wayland::Keyboard &keyboard = seat_->keyboard();
  const std::uint32_t modifiers = keyboard.activeModifiers();
  KeyPress press{timeMs, code, pressed, keyboard.key(code, pressed), modifiers};
  if (const std::uint32_t leds = keyboard.leds(); leds != leds_) {
    leds_ = leds;
    devices_.setLeds(leds);
  }
  // A key the compositor took stays its own until released.
  if (!pressed && keptKeys_.erase(code))
    return;
  if (pressed && keyFilter && keyFilter(press)) {
    keptKeys_.insert(code);
    return;
  }
  seat_->sendKey(timeMs, code, pressed);
}

std::pair<double, double> InputSeat::confine(double x, double y) const {
  double bestX = x, bestY = y, best = -1;
  for (const auto &output : server_.outputs()) {
    const Rect area = output->area();
    if (area.isEmpty())
      continue;
    // The far edges are just outside.
    const double right = area.x() + area.width();
    const double bottom = area.y() + area.height();
    const double cx = std::clamp(x, double(area.x()),
                                 std::nextafter(right, double(area.x())));
    const double cy = std::clamp(y, double(area.y()),
                                 std::nextafter(bottom, double(area.y())));
    const double distance = std::hypot(cx - x, cy - y);
    if (best < 0 || distance < best) {
      best = distance;
      bestX = cx;
      bestY = cy;
    }
  }
  return {bestX, bestY};
}

void InputSeat::moveBy(std::uint32_t timeMs, double dx, double dy) {
  moveTo(timeMs, x() + dx, y() + dy);
}

void InputSeat::moveTo(std::uint32_t timeMs, double x, double y) {
  const auto [cx, cy] = confine(x, y);
  cursor_.moveTo(cx, cy);
  if (shake_.moved(cx, cy, CursorShake::Clock::now()))
    server_.scheduleFrames();
  refocusPointer(timeMs);
}

void InputSeat::warp(double x, double y) {
  const auto [cx, cy] = confine(x, y);
  cursor_.moveTo(cx, cy);
  refocusPointer(0);
}

Surface *InputSeat::surfaceAt(double x, double y, double *localX,
                              double *localY) const {
  const auto hit = server_.scene().nodeAt(x, y);
  if (!hit || !hit->node->data)
    return nullptr;
  *localX = hit->x;
  *localY = hit->y;
  return static_cast<Surface *>(hit->node->data);
}

void InputSeat::refocusPointer(std::uint32_t timeMs) {
  if (grabbed_) {
    // The pressed surface keeps the pointer, wherever it goes.
    seat_->sendPointerMotion(timeMs, x() - originX_, y() - originY_);
    return;
  }
  double localX = 0, localY = 0;
  Surface *surface = surfaceAt(x(), y(), &localX, &localY);
  originX_ = x() - localX;
  originY_ = y() - localY;
  if (surface != seat_->pointerFocus())
    setPointerFocus(surface, localX, localY);
  else if (surface)
    seat_->sendPointerMotion(timeMs, localX, localY);
}

void InputSeat::setPointerFocus(Surface *surface, double localX,
                                double localY) {
  seat_->setPointerFocus(surface, localX, localY);
  // Over the desktop the arrow; a client sets its own when it is entered.
  if (!surface)
    cursor_.showNamed("default");
}

void InputSeat::button(std::uint32_t timeMs, std::uint32_t code, bool pressed) {
  if (!pressed && keptButtons_.erase(code))
    return;
  if (pressed && buttonFilter && buttonFilter(code, pressed)) {
    keptButtons_.insert(code);
    return;
  }
  if (pressed) {
    if (pressed_.empty() && seat_->pointerFocus()) {
      grabbed_ = seat_->pointerFocus();
      grabbedDestroying_ = grabbed_->destroying.connect([this] {
        grabbed_ = nullptr;
        grabbedDestroying_.disconnect();
      });
    }
    pressed_.insert(code);
  } else {
    pressed_.erase(code);
  }
  seat_->sendPointerButton(timeMs, code, pressed);
  if (pressed_.empty() && grabbed_) {
    // The grab ends: the pointer goes to whatever is under it now.
    grabbed_ = nullptr;
    grabbedDestroying_.disconnect();
    refocusPointer(timeMs);
  }
}

void InputSeat::scroll(const InputDevices::Scroll &event) {
  const double speed = event.touchpad ? touchpadScroll_ : mouseScroll_;
  seat_->sendPointerAxis(
      event.timeMs, event.axis, event.value * speed,
      static_cast<std::int32_t>(std::lround(event.discrete120 * speed)),
      event.source, false, event.stop);
}

void InputSeat::focusKeyboard(Surface *surface) {
  seat_->setKeyboardFocus(surface);
}

void InputSeat::stepShake() {
  const double before = shake_.growth();
  const bool moving = shake_.advance(CursorShake::Clock::now());
  if (shake_.growth() != before)
    cursor_.setMagnification(shake_.growth());
  if (moving)
    server_.scheduleFrames();
}

} // namespace LunaDash
