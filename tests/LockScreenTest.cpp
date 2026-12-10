#include "TestClient.hpp"

#include "compositor/server/InputSeat.hpp"
#include "compositor/server/LayerSurfaces.hpp"
#include "compositor/server/LockScreen.hpp"

#include "ext-session-lock-v1-client-protocol.h"

#include <linux/input-event-codes.h>

using namespace LunaDash;

namespace {

struct LockEvents {
  bool locked = false;
  bool finished = false;
  std::uint32_t serial = 0;
  std::uint32_t width = 0, height = 0;
};

const ext_session_lock_v1_listener kLock = {
    .locked =
        [](void *data, ext_session_lock_v1 *) {
          static_cast<LockEvents *>(data)->locked = true;
        },
    .finished =
        [](void *data, ext_session_lock_v1 *) {
          static_cast<LockEvents *>(data)->finished = true;
        },
};

const ext_session_lock_surface_v1_listener kLockSurface = {
    .configure =
        [](void *data, ext_session_lock_surface_v1 *, std::uint32_t serial,
           std::uint32_t width, std::uint32_t height) {
          auto *e = static_cast<LockEvents *>(data);
          e->serial = serial;
          e->width = width;
          e->height = height;
        },
};

} // namespace

int main() {
  test::startClean();
  DisplayServer::Options options;
  options.platform = "headless";
  options.outputSize = {640, 360};
  std::string error;
  auto loop = MainLoop::create();
  auto server = DisplayServer::create(*loop, options, &error);
  CHECK(server);
  auto layers = LayerSurfaces::create(*server);
  InputSeat input(*server);
  auto lockScreen = LockScreen::create(*server, input);
  CHECK(layers && lockScreen && input.start(&error));
  CHECK(server->start("ludash-test-lock", &error));
  input.seat().setCapabilities(kwx::wayland::Seat::Pointer |
                               kwx::wayland::Seat::KeyboardCap);
  std::vector<bool> changes;
  auto onChanged = lockScreen->changed.connect(
      [&](bool locked) { changes.push_back(locked); });
  // The compositor would keep every key; while locked it gets none.
  int filtered = 0;
  input.keyFilter = [&](const InputSeat::KeyPress &) {
    ++filtered;
    return true;
  };

  test::Steps steps;
  kwx::wayland::Surface *app = nullptr;
  std::thread clientThread([&] {
    test::Client client("ludash-test-lock");
    // An application, under the pointer.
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

    // Locked: everything is hidden at once.
    auto *manager = client.keep(static_cast<ext_session_lock_manager_v1 *>(
        client.bind(ext_session_lock_manager_v1_interface, 1)));
    auto *output = client.keep(
        static_cast<wl_output *>(client.bind(wl_output_interface, 4)));
    LockEvents events;
    ext_session_lock_v1 *lock =
        client.keep(ext_session_lock_manager_v1_lock(manager));
    ext_session_lock_v1_add_listener(lock, &kLock, &events);
    CHECK(client.roundtrip());
    CHECK(events.locked);
    steps.reached(2);

    // The lock screen fills the output and gets the keyboard and pointer.
    wl_surface *surface =
        client.keep(wl_compositor_create_surface(client.compositor));
    ext_session_lock_surface_v1_add_listener(
        client.keep(
            ext_session_lock_v1_get_lock_surface(lock, surface, output)),
        &kLockSurface, &events);
    CHECK(client.roundtrip());
    CHECK(events.width == 640 && events.height == 360);
    ext_session_lock_surface_v1_ack_configure(
        static_cast<ext_session_lock_surface_v1 *>(client.proxies.back()),
        events.serial);
    wl_surface_attach(surface, client.buffer(640, 360, 0xff000040), 0, 0);
    wl_surface_commit(surface);
    CHECK(client.roundtrip());
    steps.reached(3);

    client.drop(lock);
    ext_session_lock_v1_unlock_and_destroy(lock);
    CHECK(client.roundtrip());
    steps.reached(4);
    client.disconnect();
    steps.finished = true;
  });

  steps.serve(*server, [&](int step) {
    switch (step) {
    case 1:
      input.warp(60, 60);
      app = input.seat().pointerFocus();
      CHECK(app);
      input.focusKeyboard(app);
      break;
    case 2:
      CHECK(lockScreen->locked() && changes == std::vector<bool>{true});
      CHECK(!input.seat().pointerFocus() && !input.seat().keyboardFocus());
      // The application cannot take the keyboard back.
      input.focusKeyboard(app);
      CHECK(!input.seat().keyboardFocus());
      break;
    case 3: {
      kwx::wayland::Surface *lock = input.seat().keyboardFocus();
      CHECK(lock && lock != app && input.seat().pointerFocus() == lock);
      input.devices().key.emit(1, KEY_A, true);
      input.devices().key.emit(1, KEY_A, false);
      CHECK(filtered == 0);
      break;
    }
    case 4:
      CHECK(!lockScreen->locked() &&
            changes == std::vector<bool>({true, false}));
      // Back to what is under the pointer, and the filters.
      CHECK(input.seat().pointerFocus() == app);
      input.devices().key.emit(2, KEY_A, true);
      CHECK(filtered == 1);
      break;
    }
  });
  clientThread.join();
  return 0;
}
