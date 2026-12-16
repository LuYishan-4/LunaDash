#include "compositor/client/ClientWindow.hpp"
#include "compositor/input/KeyBindings.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/window/WindowRules.hpp"
#include "compositor/window/WindowSwitcher.hpp"
#include "config/desktop/DesktopPreferences.hpp"

#include <algorithm>
#include <chrono>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace LunaDash {

namespace {

using Keyboard = kwx::wayland::Keyboard;

uint32_t bindingModifiers(uint32_t modifiers) {
  uint32_t result = 0;
  if (modifiers & Keyboard::Logo)
    result |= KeyMeta;
  if (modifiers & Keyboard::Ctrl)
    result |= KeyControl;
  if (modifiers & Keyboard::Alt)
    result |= KeyAlt;
  if (modifiers & Keyboard::Shift)
    result |= KeyShift;
  return result;
}

bool keypadSymbol(xkb_keysym_t symbol) {
  return symbol >= XKB_KEY_KP_Space && symbol <= XKB_KEY_KP_Equal;
}

bool metaSymbol(xkb_keysym_t symbol) {
  return symbol == XKB_KEY_Meta_L || symbol == XKB_KEY_Meta_R ||
         symbol == XKB_KEY_Super_L || symbol == XKB_KEY_Super_R;
}

std::uint32_t nowMs() {
  return static_cast<std::uint32_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count());
}

} // namespace

void WaylandCompositor::Impl::watchInput() {
  input->keyFilter = [this](const InputSeat::KeyPress &key) {
    return handleKey(key);
  };
  input->buttonFilter = [this](std::uint32_t button, bool pressed) {
    return handleButton(button, pressed);
  };
  input->motionFilter = [this](std::uint32_t) { return handlePointerMotion(); };
  input->scrollFilter = [this](const InputDevices::Scroll &scroll,
                               double speed) {
    return handleScroll(scroll, speed);
  };
  auto &keyboard = input->seat().keyboard();
  // Letting go of Alt (Meta among workspaces) picks the window switched to.
  connections.add(keyboard.modifiersChanged.connect([this, &keyboard] {
    auto *switcher = q->windowSwitcher_.get();
    if (!switcher->active())
      return;
    const auto held = switcher->scope() == WindowSwitcher::Scope::Workspaces
                          ? Keyboard::Logo
                          : Keyboard::Alt;
    if (!(keyboard.activeModifiers() & held))
      q->finishWindowSwitch(true);
  }));
  connections.add(keyboard.keymapChanged.connect([this] {
    if (!input->seat().keyboardFocus())
      restoreLayerFocus();
  }));
}

bool WaylandCompositor::Impl::handleKey(const InputSeat::KeyPress &key) {
  auto *desktop = q;
  if (desktop->shortcutCapture_)
    return false;
  const auto &symbols = key.keysyms;
  const bool metaKey = std::ranges::any_of(symbols, metaSymbol);

  // A quick press and release of Meta alone opens the overview; Meta held
  // with another key is still a binding, and the modifier reaches clients
  // through wl_keyboard.modifiers either way.
  if (key.pressed && metaKey &&
      !(key.modifiers & (Keyboard::Ctrl | Keyboard::Alt | Keyboard::Shift))) {
    metaTapPending = true;
    metaTapKey = key.key;
    return true;
  }
  if (key.pressed)
    metaTapPending = false;
  if (!key.pressed) {
    if (metaTapKey == key.key) {
      const bool tapped = metaTapPending;
      metaTapPending = false;
      metaTapKey = 0;
      if (tapped)
        desktop->runAction("toggle-overview");
    }
    return false;
  }

  bool handled = false;
  auto *switcher = desktop->windowSwitcher_.get();
  for (const auto symbol : symbols) {
    const bool tab = symbol == XKB_KEY_Tab || symbol == XKB_KEY_ISO_Left_Tab;
    if (tab && (key.modifiers & Keyboard::Alt) &&
        !(key.modifiers & (Keyboard::Ctrl | Keyboard::Logo))) {
      desktop->beginWindowSwitch(key.modifiers & Keyboard::Shift ? -1 : 1);
      handled = true;
    } else if (switcher->active()) {
      if (symbol == XKB_KEY_Escape)
        desktop->finishWindowSwitch(false);
      else if (symbol == XKB_KEY_Return)
        desktop->finishWindowSwitch(true);
      else if (symbol == XKB_KEY_Left || symbol == XKB_KEY_Right)
        switcher->step(symbol == XKB_KEY_Left ? -1 : 1);
      else if (symbol == XKB_KEY_Up || symbol == XKB_KEY_Down)
        switcher->step(
            (symbol == XKB_KEY_Up ? -1 : 1) *
            (switcher->scope() == WindowSwitcher::Scope::Workspaces ? 5 : 1));
      handled = handled ||
                (symbol != XKB_KEY_Alt_L && symbol != XKB_KEY_Alt_R &&
                 symbol != XKB_KEY_Shift_L && symbol != XKB_KEY_Shift_R &&
                 !metaKey);
    }
  }
  // The overview's own bindings first while it is open, then the normal ones.
  if (!handled) {
    const uint32_t modifiers = bindingModifiers(key.modifiers);
    std::vector<const char *> modes;
    if (desktop->overviewOpen())
      modes.push_back("overview");
    modes.push_back("normal");
    for (const char *mode : modes)
      for (const auto symbol : symbols) {
        if (handled)
          break;
        const std::string action =
            desktop->keyBindings_->actionFor(mode, symbol, modifiers);
        if (!action.empty()) {
          desktop->runAction(action);
          handled = true;
        }
      }
  }
  if (!handled && std::ranges::any_of(symbols, keypadSymbol))
    ++desktop->keyboardDiagnostics_.keypadKeyForwards;
  return handled;
}

bool WaylandCompositor::Impl::handleButton(std::uint32_t button, bool pressed) {
  auto *desktop = q;
  if (button == BTN_FORWARD) {
    if (pressed &&
        (input->seat().keyboard().activeModifiers() & Keyboard::Logo)) {
      orbitPointerConsumed = true;
      desktop->runAction("open-orbit");
      return true;
    }
    if (!pressed && orbitPointerConsumed) {
      orbitPointerConsumed = false;
      return true;
    }
  }
  if (desktop->overviewPointerButton(button, pressed))
    return true;
  if (pointerWindow) {
    // A client's own move or resize had the press; its release still
    // reaches the client.
    if (!pressed && button == pointerButton)
      finishWindowPointer(true);
    return true;
  }
  if (!pressed)
    return false;
  double sx = 0, sy = 0;
  auto *surface = input->surfaceAt(input->x(), input->y(), &sx, &sy);
  if (desktop->windowSwitcher_->active() && clientForSurface(surface))
    return true;
  if (input->pointerGrabbed())
    return false;
  if (beginBorderResize(button) || beginWindowPointer(button))
    return true;
  if (auto *client = clientForSurface(surface))
    desktop->focus(client);
  else if (auto *layer = onDemandLayer(surface);
           layer && !shellOverlayHasKeyboard())
    focusSurface(&layer->surface());
  return false;
}

bool WaylandCompositor::Impl::handlePointerMotion() {
  if (updateWindowPointer())
    return true;
  // A surface with a button down keeps the pointer.
  if (input->pointerGrabbed())
    return false;
  if (q->overviewPointerMotion())
    return true;
  // At a floating window's edge, or in the gap between tiles, the pointer
  // resizes.
  ClientWindow *bordered = nullptr;
  if (const auto edges = resizeEdgesAt(input->x(), input->y(), &bordered)) {
    input->clearPointerFocus();
    setCursorImage(windowResizeCursor(edges));
    return true;
  }
  // Off the edge: the arrow until the surface entered sets its own.
  if (cursorImage != "default")
    setCursorImage("default");
  return false;
}

bool WaylandCompositor::Impl::handleScroll(const InputDevices::Scroll &scroll,
                                           double speed) {
  using Seat = kwx::wayland::Seat;
  const bool finger = scroll.source == Seat::AxisSource::Finger;
  // In the overview a horizontal wheel, or Shift with the vertical one, moves
  // between the windows of a workspace; a wheel's notch is one step there.
  const bool shift = input->seat().keyboard().activeModifiers() & Keyboard::Shift;
  if (q->overviewAxis(finger ? scroll.value * speed : scroll.value,
                      scroll.axis != Seat::Axis::Vertical || shift, finger))
    return true;
  auto *switcher = q->windowSwitcher_.get();
  if (!switcher->active())
    return false;
  if (scroll.value != 0)
    switcher->step(scroll.value < 0 ? -1 : 1);
  return true;
}

void WaylandCompositor::Impl::setCursorImage(const std::string &name) {
  if (!input)
    return;
  input->cursor().showNamed(name);
  cursorImage = name;
}

void WaylandCompositor::Impl::focusSurface(kwx::wayland::Surface *surface) {
  if (surface && input)
    input->focusKeyboard(surface);
}

void WaylandCompositor::Impl::schedulePointerRebase() {
  if (pointerRebaseScheduled)
    return;
  pointerRebaseScheduled = true;
  scheduleCallback(0, [this] {
    pointerRebaseScheduled = false;
    if (input && !pointerWindow)
      input->refocusPointer(nowMs());
  });
}

void WaylandCompositor::Impl::sessionLockChanged(bool locked) {
  if (locked) {
    if (pointerWindow)
      finishWindowPointer(false);
    if (q->windowSwitcher_->active())
      q->finishWindowSwitch(false);
    if (q->overviewOpen())
      q->closeOverview();
  } else {
    q->synchronizeWindowFocus();
  }
  schedulePointerRebase();
}

void WaylandCompositor::applyInputConfiguration() {
  if (d && d->input)
    d->input->applyPreferences(desktopPreferences());
}

} // namespace LunaDash
