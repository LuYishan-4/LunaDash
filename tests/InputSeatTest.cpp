#include "TestClient.hpp"

#include "compositor/server/InputSeat.hpp"
#include "compositor/server/LayerSurfaces.hpp"

#include "pointer-constraints-unstable-v1-client-protocol.h"
#include "relative-pointer-unstable-v1-client-protocol.h"

#include <linux/input-event-codes.h>

#include <cmath>
#include <utility>

using namespace LunaDash;

namespace {

// What the client's pointer and keyboard were sent.
struct Events {
  wl_surface *pointerFocus = nullptr;
  std::uint32_t enterSerial = 0;
  double x = 0, y = 0;
  int buttons = 0;
  double axis = 0;
  std::int32_t axis120 = 0;
  wl_surface *keyboardFocus = nullptr;
  std::vector<std::uint32_t> keys;
  bool locked = false;
  double relativeX = 0;
};

const wl_pointer_listener kPointer = {
    .enter =
        [](void *data, wl_pointer *, std::uint32_t serial, wl_surface *surface,
           wl_fixed_t x, wl_fixed_t y) {
          auto *e = static_cast<Events *>(data);
          e->pointerFocus = surface;
          e->enterSerial = serial;
          e->x = wl_fixed_to_double(x);
          e->y = wl_fixed_to_double(y);
        },
    .leave =
        [](void *data, wl_pointer *, std::uint32_t, wl_surface *) {
          static_cast<Events *>(data)->pointerFocus = nullptr;
        },
    .motion =
        [](void *data, wl_pointer *, std::uint32_t, wl_fixed_t x,
           wl_fixed_t y) {
          auto *e = static_cast<Events *>(data);
          e->x = wl_fixed_to_double(x);
          e->y = wl_fixed_to_double(y);
        },
    .button = [](void *data, wl_pointer *, std::uint32_t, std::uint32_t,
                 std::uint32_t,
                 std::uint32_t) { ++static_cast<Events *>(data)->buttons; },
    .axis =
        [](void *data, wl_pointer *, std::uint32_t, std::uint32_t,
           wl_fixed_t value) {
          static_cast<Events *>(data)->axis += wl_fixed_to_double(value);
        },
    .frame = [](void *, wl_pointer *) {},
    .axis_source = [](void *, wl_pointer *, std::uint32_t) {},
    .axis_stop = [](void *, wl_pointer *, std::uint32_t, std::uint32_t) {},
    .axis_discrete = [](void *, wl_pointer *, std::uint32_t, std::int32_t) {},
    .axis_value120 =
        [](void *data, wl_pointer *, std::uint32_t, std::int32_t value) {
          static_cast<Events *>(data)->axis120 += value;
        },
    .axis_relative_direction = [](void *, wl_pointer *, std::uint32_t,
                                  std::uint32_t) {},
};

const wl_keyboard_listener kKeyboard = {
    .keymap = [](void *, wl_keyboard *, std::uint32_t, std::int32_t fd,
                 std::uint32_t) { close(fd); },
    .enter =
        [](void *data, wl_keyboard *, std::uint32_t, wl_surface *surface,
           wl_array *) {
          static_cast<Events *>(data)->keyboardFocus = surface;
        },
    .leave =
        [](void *data, wl_keyboard *, std::uint32_t, wl_surface *) {
          static_cast<Events *>(data)->keyboardFocus = nullptr;
        },
    .key =
        [](void *data, wl_keyboard *, std::uint32_t, std::uint32_t,
           std::uint32_t key,
           std::uint32_t) { static_cast<Events *>(data)->keys.push_back(key); },
    .modifiers = [](void *, wl_keyboard *, std::uint32_t, std::uint32_t,
                    std::uint32_t, std::uint32_t, std::uint32_t) {},
    .repeat_info = [](void *, wl_keyboard *, std::int32_t, std::int32_t) {},
};

const zwp_locked_pointer_v1_listener kLocked = {
    .locked =
        [](void *data, zwp_locked_pointer_v1 *) {
          static_cast<Events *>(data)->locked = true;
        },
    .unlocked =
        [](void *data, zwp_locked_pointer_v1 *) {
          static_cast<Events *>(data)->locked = false;
        },
};

const zwp_relative_pointer_v1_listener kRelative = {
    .relative_motion =
        [](void *data, zwp_relative_pointer_v1 *, std::uint32_t, std::uint32_t,
           wl_fixed_t dx, wl_fixed_t, wl_fixed_t, wl_fixed_t) {
          static_cast<Events *>(data)->relativeX += wl_fixed_to_double(dx);
        },
};

void shakeCheck() {
  // Back and forth fast over a short span grows the cursor; it shrinks back
  // once the shaking stops.
  CursorShake shake;
  const auto start = CursorShake::Clock::now();
  bool shaken = false;
  for (int i = 0; i < 12; ++i)
    shaken |= shake.moved(i % 2 ? 160 : 100, 100,
                          start + std::chrono::milliseconds(30 * i));
  CHECK(shaken);
  auto now = start + std::chrono::milliseconds(400);
  CHECK(shake.advance(now) && shake.growth() > 1.0);
  for (int i = 0; i < 300 && shake.advance(now); ++i)
    now += std::chrono::milliseconds(16);
  CHECK(shake.growth() == 1.0);
  // A long, straight move is no shake.
  CursorShake straight;
  for (int i = 0; i < 12; ++i)
    CHECK(!straight.moved(20.0 * i, 0, start + std::chrono::milliseconds(i)));
}

} // namespace

int main() {
  test::startClean();
  shakeCheck();

  DisplayServer::Options options;
  options.platform = "headless";
  options.outputSize = {640, 360};
  std::string error;
  auto loop = MainLoop::create();
  auto server = DisplayServer::create(*loop, options, &error);
  CHECK(server);
  auto layers = LayerSurfaces::create(*server);
  InputSeat input(*server);
  CHECK(layers && input.start(&error));
  CHECK(server->start("ludash-test-input", &error));
  // Headless has no devices; the test stands in for them.
  input.seat().setCapabilities(kwx::wayland::Seat::Pointer |
                               kwx::wayland::Seat::KeyboardCap);
  nlohmann::json preferences = {{"keyboardLayout", "us"},
                                {"mouseScrollSpeed", 200}};
  input.applyPreferences(preferences);
  // The pointer starts in the middle of the output.
  CHECK(input.x() == 320 && input.y() == 180);
  CHECK(!input.cursor().hidden());

  // Presses and releases, the release of a kept key included.
  std::vector<std::pair<std::uint32_t, bool>> filtered;
  input.keyFilter = [&](const InputSeat::KeyPress &press) {
    filtered.emplace_back(press.key, press.pressed);
    return press.key == KEY_A;
  };
  InputDevices &devices = input.devices();

  test::Steps steps;
  Events events;
  std::thread clientThread([&] {
    test::Client client("ludash-test-input");
    CHECK(client.seat);
    wl_pointer *pointer = client.keep(wl_seat_get_pointer(client.seat));
    wl_pointer_add_listener(pointer, &kPointer, &events);
    wl_keyboard *keyboard = client.keep(wl_seat_get_keyboard(client.seat));
    wl_keyboard_add_listener(keyboard, &kKeyboard, &events);
    // A 100x100 square at (50, 50).
    test::LayerClient square(client, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY,
                             [](zwlr_layer_surface_v1 *l) {
                               zwlr_layer_surface_v1_set_anchor(
                                   l, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
                                          ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT);
                               zwlr_layer_surface_v1_set_size(l, 100, 100);
                               zwlr_layer_surface_v1_set_margin(l, 50, 0, 0,
                                                                50);
                             });
    square.map(client, 0xff808080);
    steps.reached(1);

    // Pointed at, then moved over.
    CHECK(client.roundtrip());
    CHECK(events.pointerFocus == square.surface && events.x == 10 &&
          events.y == 20);
    steps.reached(2);
    CHECK(client.roundtrip());
    CHECK(events.x == 15 && events.y == 25);
    // Its own cursor, then none.
    wl_surface *cursor =
        client.keep(wl_compositor_create_surface(client.compositor));
    wl_surface_attach(cursor, client.buffer(8, 8, 0xffffffff), 0, 0);
    wl_surface_commit(cursor);
    wl_pointer_set_cursor(pointer, events.enterSerial, cursor, 1, 1);
    CHECK(client.roundtrip());
    steps.reached(3);
    wl_pointer_set_cursor(pointer, events.enterSerial, nullptr, 0, 0);
    CHECK(client.roundtrip());
    steps.reached(4);

    // Dragged out while pressed, it stays; released, it leaves.
    CHECK(client.roundtrip());
    CHECK(events.buttons == 1 && events.pointerFocus == square.surface &&
          events.x == 250 && events.y == 280);
    steps.reached(5);
    CHECK(client.roundtrip());
    CHECK(events.buttons == 2 && !events.pointerFocus);
    steps.reached(6);

    // Keys: the compositor keeps A, S goes through.
    CHECK(client.roundtrip());
    CHECK(events.keyboardFocus == square.surface);
    CHECK(events.keys == std::vector<std::uint32_t>({KEY_S, KEY_S}));
    // Scrolled at twice the speed.
    CHECK(events.axis == 20 && events.axis120 == 240);

    // A game locks the pointer and reads raw motion.
    auto *constraints = client.keep(static_cast<zwp_pointer_constraints_v1 *>(
        client.bind(zwp_pointer_constraints_v1_interface, 1)));
    auto *relatives =
        client.keep(static_cast<zwp_relative_pointer_manager_v1 *>(
            client.bind(zwp_relative_pointer_manager_v1_interface, 1)));
    zwp_locked_pointer_v1_add_listener(
        client.keep(zwp_pointer_constraints_v1_lock_pointer(
            constraints, square.surface, pointer, nullptr,
            ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT)),
        &kLocked, &events);
    zwp_relative_pointer_v1_add_listener(
        client.keep(zwp_relative_pointer_manager_v1_get_relative_pointer(
            relatives, pointer)),
        &kRelative, &events);
    CHECK(client.roundtrip());
    CHECK(events.locked);
    steps.reached(7);
    CHECK(client.roundtrip());
    CHECK(events.relativeX == 30);
    client.disconnect();
    steps.finished = true;
  });

  kwx::wayland::Surface *square = nullptr;
  steps.serve(*server, [&](int step) {
    switch (step) {
    case 1:
      devices.pointerWarp.emit(1, 60, 70);
      devices.pointerFrame.emit();
      square = input.seat().pointerFocus();
      CHECK(square);
      break;
    case 2:
      devices.pointerMotion.emit(2, 5, 5, 5, 5);
      devices.pointerFrame.emit();
      break;
    case 3:
      CHECK(!input.cursor().hidden());
      break;
    case 4:
      CHECK(input.cursor().hidden());
      devices.pointerButton.emit(3, BTN_LEFT, true);
      devices.pointerFrame.emit();
      devices.pointerMotion.emit(4, 235, 255, 235, 255);
      devices.pointerFrame.emit();
      break;
    case 5:
      devices.pointerButton.emit(5, BTN_LEFT, false);
      devices.pointerFrame.emit();
      // Off the desktop: the arrow again.
      CHECK(!input.seat().pointerFocus() && !input.cursor().hidden());
      break;
    case 6:
      input.focusKeyboard(square);
      for (const auto key : {KEY_A, KEY_S})
        for (const bool pressed : {true, false})
          devices.key.emit(6, key, pressed);
      {
        using Keys = std::vector<std::pair<std::uint32_t, bool>>;
        const Keys expected{
            {KEY_A, true}, {KEY_A, false}, {KEY_S, true}, {KEY_S, false}};
        CHECK(filtered == expected);
      }
      input.warp(60, 60);
      devices.pointerScroll.emit({7, kwx::wayland::Seat::Axis::Vertical, 10,
                                  120, kwx::wayland::Seat::AxisSource::Wheel,
                                  false, false});
      devices.pointerFrame.emit();
      break;
    case 7:
      // Locked: raw motion goes out, the pointer stays.
      devices.pointerMotion.emit(8, 30, 0, 30, 0);
      devices.pointerFrame.emit();
      CHECK(input.x() == 60 && input.y() == 60);
      break;
    }
  });
  clientThread.join();

  // The pointer stays on the outputs.
  input.warp(-100, 5000);
  CHECK(input.x() == 0 && input.y() < 360 && input.y() > 359);
  return 0;
}
