#include "compositor/server/InputSeat.hpp"

#include "compositor/server/InputPreferences.hpp"
#include "config/desktop/PreferenceKeys.hpp"
#include "core/filesystem/FileIo.hpp"
#include "core/log/Log.hpp"

#include <krakenwx/wayland/session/Session.hpp>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <cmath>

namespace LunaDash {

using kwx::wayland::Surface;
namespace wl = kwx::wayland;

namespace {

// Maps a point of a node's own units to layout coordinates.
std::pair<double, double> toLayout(const kwx::scene::Node &node, double x,
                                   double y) {
  const kwx::Mat4 m = node.layoutMatrix();
  const double w = m(3, 0) * x + m(3, 1) * y + m(3, 3);
  return {(m(0, 0) * x + m(0, 1) * y + m(0, 3)) / w,
          (m(1, 0) * x + m(1, 1) * y + m(1, 3)) / w};
}

} // namespace

InputSeat::InputSeat(DisplayServer &server)
    : server_(server), seat_(wl::Seat::create(server.display(), "seat0")),
      dragIcon_(server.scene().root()), inputPopups_(server.scene().root()),
      cursor_(server.loop(), server.scene(), server.device()),
      dataDevices_(wl::DataDeviceManager::create(server.display())),
      primarySelection_(wl::PrimarySelectionManager::create(server.display())),
      dataControl_(wl::DataControlManager::create(server.display())),
      cursorShapes_(wl::CursorShapeManager::create(server.display())),
      relativePointers_(wl::RelativePointerManager::create(server.display())),
      constraints_(wl::PointerConstraints::create(server.display())),
      idleNotifier_(wl::IdleNotifier::create(server.display())),
      idleInhibitors_(wl::IdleInhibitManager::create(server.display())),
      textInputs_(wl::TextInputManager::create(server.display())),
      inputMethods_(wl::InputMethodManager::create(server.display())),
      virtualKeyboards_(wl::VirtualKeyboardManager::create(server.display())),
      devices_(server) {
  dragIcon_.setInput(false);
  inputPopups_.setInput(false);
  if (textInputs_ && inputMethods_) {
    textRelay_ = std::make_unique<wl::TextInputRelay>(*seat_, *textInputs_,
                                                      *inputMethods_);
    keep(textRelay_->newPopup.connect([this](wl::InputPopup &popup) {
      auto added = std::make_unique<InputPopup>();
      added->popup = &popup;
      added->tree =
          std::make_unique<wl::SurfaceTree>(popup.surface(), inputPopups_);
      added->committed =
          popup.committed.connect([this] { placeInputPopups(); });
      added->destroying = popup.destroying.connect([this, raw = &popup] {
        std::erase_if(popups_,
                      [raw](const auto &p) { return p->popup == raw; });
      });
      popups_.push_back(std::move(added));
      placeInputPopups();
    }));
  }
  if (virtualKeyboards_)
    keep(virtualKeyboards_->newVirtualKeyboard.connect(
        [this](wl::VirtualKeyboard &keyboard) {
          addVirtualKeyboard(keyboard);
        }));
  if (cursorShapes_)
    keep(cursorShapes_->requestShape.connect(
        [this](const wl::CursorShapeManager::Request &request) {
          const Surface *focus = seat_->pointerFocus();
          if (&request.seat == seat_.get() && focus &&
              focus->client() == request.client)
            cursor_.showNamed(wl::CursorShapeManager::name(request.shape));
        }));
  if (constraints_)
    keep(constraints_->newConstraint.connect(
        [this](wl::PointerConstraint &) { updateConstraint(); }));
  keep(seat_->keyboardFocusChanged.connect([this] { updateConstraint(); }));
  if (idleInhibitors_)
    keep(idleInhibitors_->newInhibitor.connect(
        [this](wl::IdleInhibitor &inhibitor) {
          // Any inhibitor holds idling off, as long as it lives.
          idleNotifier_->setInhibited(true);
          watch(&inhibitor, inhibitor.destroying.connect([this,
                                                          raw = &inhibitor] {
            const auto &all = idleInhibitors_->inhibitors();
            idleNotifier_->setInhibited(std::ranges::any_of(
                all, [raw](const wl::IdleInhibitor *i) { return i != raw; }));
            watched_.erase(raw);
          }));
        }));
  if (dataDevices_)
    keep(dataDevices_->dragStarted.connect(
        [this](wl::Drag &drag) { startDrag(drag); }));
  if (const int size = environmentInt("XCURSOR_SIZE"); size > 0)
    cursorSize_ = size;
  cursor_.setTheme("", cursorSize_);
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
  keep(devices_.pointerMotion.connect([this](std::uint32_t time, double dx,
                                             double dy, double rawDx,
                                             double rawDy) {
    if (relativePointers_)
      relativePointers_->sendMotion(*seat_, std::uint64_t{time} * 1000, dx, dy,
                                    rawDx, rawDy);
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
  keep(devices_.devicesChanged.connect([this] { updateCapabilities(); }));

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
  if (!seat_ || !dataDevices_ || !primarySelection_ || !dataControl_ ||
      !cursorShapes_ || !relativePointers_ || !constraints_ || !idleNotifier_ ||
      !idleInhibitors_ || !textRelay_ || !virtualKeyboards_) {
    *error = "Could not create the seat's globals.";
    return false;
  }
  if (!devices_.start(error))
    return false;
  updateCapabilities();
  return true;
}

void InputSeat::updateCapabilities() {
  // A virtual keyboard is a keyboard too: clients need one to receive its
  // keys, on a seat without a physical one as well.
  seat_->setCapabilities(
      devices_.capabilities() |
      (virtualKeyboardCount_ > 0 ? kwx::wayland::Seat::KeyboardCap : 0));
}

void InputSeat::applyPreferences(const nlohmann::json &preferences) {
  std::string error;
  if (!applyKeyboardPreferences(*seat_, preferences, !keyboardConfigured_,
                                &error))
    logWarning("LunaDash keyboard: %s", error.c_str());
  keyboardConfigured_ = true;
  leds_ = seat_->keyboard().leds();
  devices_.setLeds(leds_);
  devices_.applyPreferences(preferences);
  mouseScroll_ =
      preferenceValue(preferences, Preference::mouseScrollSpeed) / 100.0;
  touchpadScroll_ =
      preferenceValue(preferences, Preference::touchpadScrollSpeed) / 100.0;
}

void InputSeat::activity() { idleNotifier_->activity(*seat_); }

bool InputSeat::switchVt(const std::vector<std::uint32_t> &keysyms) {
  kwx::wayland::Session *session = server_.session();
  if (!session)
    return false;
  for (const std::uint32_t keysym : keysyms)
    if (keysym >= XKB_KEY_XF86Switch_VT_1 &&
        keysym <= XKB_KEY_XF86Switch_VT_12) {
      const int vt = static_cast<int>(keysym - XKB_KEY_XF86Switch_VT_1) + 1;
      if (!session->switchVt(vt))
        logWarning("LunaDash: could not switch to virtual terminal %d", vt);
      return true;
    }
  return false;
}

void InputSeat::key(std::uint32_t timeMs, std::uint32_t code, bool pressed) {
  activity();
  // Clients follow the keyboard that types.
  seat_->setActiveKeyboard(nullptr);
  kwx::wayland::Keyboard &keyboard = seat_->keyboard();
  const std::uint32_t modifiers = keyboard.activeModifiers();
  KeyPress press{timeMs, code, pressed, keyboard.key(code, pressed), modifiers};
  if (const std::uint32_t leds = keyboard.leds(); leds != leds_) {
    leds_ = leds;
    devices_.setLeds(leds);
  }
  // Ctrl+Alt+F1-F12 switch virtual terminals before anything else sees the
  // keys, locked or not: the way out to a text console.
  if (pressed && switchVt(press.keysyms))
    return;
  if (lock_) {
    keptKeys_.erase(code);
    seat_->sendKey(timeMs, code, pressed);
    return;
  }
  const bool kept = keyFilter && keyFilter(press);
  // A key the compositor took stays its own until released.
  if (!pressed && keptKeys_.erase(code))
    return;
  if (pressed && kept) {
    keptKeys_.insert(code);
    return;
  }
  // An input method holding the keyboard for a text field gets the keys.
  if (wl::KeyboardGrab *grab = textRelay_->keyboardGrab();
      grab && textRelay_->active()) {
    grab->sendKey(timeMs, code, pressed);
    grab->sendModifiers(keyboard.modifiers());
    return;
  }
  seat_->sendKey(timeMs, code, pressed);
}

void InputSeat::addVirtualKeyboard(wl::VirtualKeyboard &keyboard) {
  ++virtualKeyboardCount_;
  updateCapabilities();
  watch(&keyboard, keyboard.key.connect([this, &keyboard](std::uint32_t time,
                                                          std::uint32_t code,
                                                          bool pressed) {
    virtualKey(keyboard, time, code, pressed);
  }));
  watch(&keyboard, keyboard.destroying.connect([this, &keyboard] {
    if (&seat_->activeKeyboard() == &keyboard.keyboard())
      seat_->setActiveKeyboard(nullptr);
    --virtualKeyboardCount_;
    updateCapabilities();
    watched_.erase(&keyboard);
  }));
}

void InputSeat::virtualKey(wl::VirtualKeyboard &keyboard, std::uint32_t timeMs,
                           std::uint32_t code, bool pressed) {
  activity();
  // The input method's own keyboard types back into the field with the
  // seat's keymap; another (a remapper, a recorder) types with its own.
  const wl::InputMethod *method = textRelay_->inputMethod();
  const bool fromInputMethod = method && method->client() == keyboard.client();
  seat_->setActiveKeyboard(fromInputMethod || !keyboard.hasKeymap()
                               ? nullptr
                               : &keyboard.keyboard());
  if (fromInputMethod)
    seat_->keyboard().key(code, pressed);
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
  activity();
  if (constraint_) {
    // Locked, it stays; confined, it moves only inside the region, sliding
    // along its edges.
    if (constraint_->type() == wl::PointerConstraint::Type::Lock)
      return;
    const double ox = this->x() - originX_, oy = this->y() - originY_;
    const double lx = x - originX_, ly = y - originY_;
    if (inRegion(*constraint_, lx, ly)) {
    } else if (inRegion(*constraint_, lx, oy)) {
      y = this->y();
    } else if (inRegion(*constraint_, ox, ly)) {
      x = this->x();
    } else {
      return;
    }
  }
  const auto [cx, cy] = confine(x, y);
  cursor_.moveTo(cx, cy);
  if (shake_.moved(cx, cy, CursorShake::Clock::now()))
    server_.scheduleFrames();
  refocusPointer(timeMs);
}

bool InputSeat::inRegion(const wl::PointerConstraint &constraint, double localX,
                         double localY) {
  const Surface &surface = constraint.surface();
  const kwx::Point point(static_cast<int>(std::floor(localX)),
                         static_cast<int>(std::floor(localY)));
  if (const auto &region = constraint.region())
    return region->contains(point);
  return point.x >= 0 && point.y >= 0 && point.x < surface.width() &&
         point.y < surface.height();
}

void InputSeat::updateConstraint() {
  Surface *focus = seat_->pointerFocus();
  // Only the client with the keyboard keeps the pointer: a game left with
  // Alt+Tab, or under a shell panel, lets it go.
  const Surface *typing = seat_->keyboardFocus();
  wl::PointerConstraint *next =
      focus && typing && typing->client() == focus->client()
          ? constraints_->constraint(*seat_, *focus)
          : nullptr;
  if (next &&
      (next->defunct() || !inRegion(*next, x() - originX_, y() - originY_)))
    next = nullptr;
  if (next == constraint_)
    return;
  if (wl::PointerConstraint *previous = constraint_) {
    constraint_ = nullptr;
    constraintDestroying_.disconnect();
    const auto hint = previous->cursorHint();
    const bool locked = previous->type() == wl::PointerConstraint::Type::Lock;
    previous->deactivate();
    // A lock ends where the client says the cursor is.
    if (locked && hint)
      cursor_.moveTo(originX_ + hint->first, originY_ + hint->second);
  }
  if (!next)
    return;
  constraint_ = next;
  constraintDestroying_ = next->destroying.connect([this] {
    constraint_ = nullptr;
    constraintDestroying_.disconnect();
  });
  next->activate();
}

void InputSeat::warp(double x, double y) {
  const auto [cx, cy] = confine(x, y);
  cursor_.moveTo(cx, cy);
  refocusPointer(0);
}

Surface *InputSeat::surfaceAt(double x, double y, double *localX,
                              double *localY) const {
  const auto hit = server_.scene().nodeAt(x, y);
  if (!hit || !hit->node->data || !unlocked(*hit->node))
    return nullptr;
  *localX = hit->x;
  *localY = hit->y;
  return static_cast<Surface *>(hit->node->data);
}

void InputSeat::refocusPointer(std::uint32_t timeMs) {
  if (drag_) {
    dragMotion(timeMs);
    return;
  }
  if (!lock_ && motionFilter && motionFilter(timeMs))
    return;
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
  updateConstraint();
}

void InputSeat::clearPointerFocus() {
  if (seat_->pointerFocus())
    setPointerFocus(nullptr, 0, 0);
}

void InputSeat::setPointerFocus(Surface *surface, double localX,
                                double localY) {
  seat_->setPointerFocus(surface, localX, localY);
  // Over the desktop the arrow; a client sets its own when it is entered.
  if (!surface)
    cursor_.showNamed("default");
}

void InputSeat::button(std::uint32_t timeMs, std::uint32_t code, bool pressed) {
  activity();
  if (!pressed && keptButtons_.erase(code)) {
    if (!lock_ && buttonFilter)
      buttonFilter(code, pressed);
    return;
  }
  if (drag_) {
    // The drag holds the pointer: releasing the last button drops.
    if (pressed)
      pressed_.insert(code);
    else if (pressed_.erase(code) && pressed_.empty())
      drag_->drop(timeMs);
    return;
  }
  const bool kept = !lock_ && buttonFilter && buttonFilter(code, pressed);
  if (pressed && kept) {
    keptButtons_.insert(code);
    return;
  }
  if (pressed) {
    if (pressed_.empty() && seat_->pointerFocus()) {
      grabbed_ = seat_->pointerFocus();
      grabButton_ = code;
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
  activity();
  const double speed = event.touchpad ? touchpadScroll_ : mouseScroll_;
  if (!lock_ && scrollFilter && scrollFilter(event, speed))
    return;
  seat_->sendPointerAxis(
      event.timeMs, event.axis, event.value * speed,
      static_cast<std::int32_t>(std::lround(event.discrete120 * speed)),
      event.source, false, event.stop);
}

void InputSeat::startDrag(wl::Drag &drag) {
  drag_ = &drag;
  // The seat cleared the pointer focus; the drag has the pointer now.
  grabbed_ = nullptr;
  grabbedDestroying_.disconnect();
  if (drag.icon())
    dragIconTree_ = std::make_unique<wl::SurfaceTree>(*drag.icon(), dragIcon_);
  dragEnded_ = drag.ended.connect([this] {
    drag_ = nullptr;
    dragIconTree_.reset();
    dragEnded_.disconnect();
    pressed_.clear();
    refocusPointer(0);
  });
  dragMotion(0);
}

void InputSeat::dragMotion(std::uint32_t timeMs) {
  if (dragIconTree_)
    dragIconTree_->tree().setPosition(static_cast<float>(x() + drag_->iconX()),
                                      static_cast<float>(y() + drag_->iconY()));
  double localX = 0, localY = 0;
  Surface *surface = surfaceAt(x(), y(), &localX, &localY);
  if (surface != drag_->focus())
    drag_->setFocus(surface, localX, localY);
  else if (surface)
    drag_->motion(timeMs, localX, localY);
}

const kwx::scene::Node *InputSeat::nodeOf(const Surface &surface) const {
  // Depth first, from the top.
  std::vector<const kwx::scene::Node *> open{&server_.scene().root()};
  while (!open.empty()) {
    const kwx::scene::Node *node = open.back();
    open.pop_back();
    if (node->data == &surface)
      return node;
    if (node->kind() == kwx::scene::Node::Kind::Tree)
      for (const kwx::scene::Node *child :
           static_cast<const kwx::scene::Tree *>(node)->children())
        open.push_back(child);
  }
  return nullptr;
}

void InputSeat::placeInputPopups() {
  // Under the text cursor of the active field.
  const wl::TextInput *text = textRelay_->active();
  const kwx::scene::Node *field =
      text && text->focus() ? nodeOf(*text->focus()) : nullptr;
  const auto &cursor = text ? text->current().cursorRectangle : std::nullopt;
  for (const auto &popup : popups_) {
    popup->tree->tree().setEnabled(field && cursor);
    if (!field || !cursor)
      continue;
    const auto [px, py] =
        toLayout(*field, cursor->x, cursor->y + cursor->height);
    popup->tree->tree().setPosition(static_cast<float>(px),
                                    static_cast<float>(py));
  }
}

void InputSeat::focusKeyboard(Surface *surface) {
  if (lock_ && surface) {
    const kwx::scene::Node *node = nodeOf(*surface);
    if (!node || !unlocked(*node))
      return;
  }
  seat_->setKeyboardFocus(surface);
}

bool InputSeat::unlocked(const kwx::scene::Node &node) const {
  if (!lock_)
    return true;
  for (const kwx::scene::Node *at = &node; at; at = at->parent())
    if (at == lock_)
      return true;
  return false;
}

void InputSeat::setLock(const kwx::scene::Tree *lock) {
  lock_ = lock;
  // Nothing held from before goes on: grabs, the keyboard and the pointer
  // start over.
  grabbed_ = nullptr;
  grabbedDestroying_.disconnect();
  pressed_.clear();
  if (lock)
    seat_->setKeyboardFocus(nullptr);
  refocusPointer(0);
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
