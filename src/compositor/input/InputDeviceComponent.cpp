#include "compositor/input/InputDeviceComponent.hpp"
#include "compositor/input/Pointer.hpp"
#include "compositor/wayland/WaylandCompositor.hpp"
#include "config/desktop/DesktopPreferences.hpp"
#include "config/desktop/PreferenceKeys.hpp"

#include <vector>

namespace LunaDash {

bool WaylandCompositor::Impl::InputDeviceComponent::start() {
  impl->virtualKeyboardManager =
      wlr_virtual_keyboard_manager_v1_create(impl->display);
  if (!impl->virtualKeyboardManager)
    return impl->fail("wlroots could not create the virtual-keyboard global.");
  listen<&InputDeviceComponent::onNewInput, &InputDeviceComponent::newInput>(
      &impl->backend->events.new_input);
  listen<&InputDeviceComponent::onNewVirtualKeyboard,
         &InputDeviceComponent::newVirtualKeyboard>(
      &impl->virtualKeyboardManager->events.new_virtual_keyboard);
  impl->applyPointerConfig();
  return true;
}

void WaylandCompositor::Impl::InputDeviceComponent::onNewInput(
    wlr_input_device *device) {
  if (!device)
    return;
  switch (device->type) {
  case WLR_INPUT_DEVICE_KEYBOARD:
    impl->addKeyboard(wlr_keyboard_from_input_device(device), false);
    break;
  case WLR_INPUT_DEVICE_POINTER:
    applyPointerPreferences(device, desktopPreferences());
    impl->pointers.push_back(new PointerState(impl, device));
    wlr_cursor_attach_input_device(impl->cursor, device);
    impl->updateSeatCapabilities();
    break;
  default:
    break;
  }
}

WaylandCompositor::Impl::PointerState::PointerState(
    Impl *owner, wlr_input_device *inputDevice)
    : impl(owner), device(inputDevice) {
  listen<&PointerState::onDestroy, &PointerState::destroy>(
      &device->events.destroy);
}

void WaylandCompositor::Impl::PointerState::onDestroy() {
  auto *owner = impl;
  std::erase(owner->pointers, this);
  delete this;
  owner->updateSeatCapabilities();
}

void WaylandCompositor::Impl::applyPointerConfig() {
  const auto preferences = desktopPreferences();
  mouseScroll =
      preferenceValue(preferences, Preference::mouseScrollSpeed) / 100.0;
  touchpadScroll =
      preferenceValue(preferences, Preference::touchpadScrollSpeed) / 100.0;
  for (const auto *state : pointers)
    applyPointerPreferences(state->device, preferences);
}

void WaylandCompositor::Impl::InputDeviceComponent::onNewVirtualKeyboard(
    wlr_virtual_keyboard_v1 *keyboard) {
  if (keyboard)
    impl->addKeyboard(&keyboard->keyboard, true,
                      keyboard->resource
                          ? wl_resource_get_client(keyboard->resource)
                          : nullptr);
}

} // namespace LunaDash
