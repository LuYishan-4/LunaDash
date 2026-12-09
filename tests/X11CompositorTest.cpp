#include "RootfulXwayland.hpp"

#include "compositor/xsession/X11Compositor.hpp"
#include "compositor/xsession/X11InputPreferences.hpp"
#include "compositor/xsession/X11Windows.hpp"

#include <nlohmann/json.hpp>

#include <xcb/xcb.h>
#include <xcb/xtest.h>

#include <chrono>

using namespace LunaDash;

namespace {

struct Client {
  xcb_connection_t *c;
  const xcb_screen_t *screen;

  xcb_atom_t atom(const char *name) const {
    xcb_intern_atom_reply_t *reply = xcb_intern_atom_reply(
        c,
        xcb_intern_atom(c, 0, static_cast<std::uint16_t>(strlen(name)), name),
        nullptr);
    const xcb_atom_t result = reply->atom;
    free(reply);
    return result;
  }

  xcb_window_t window(int x, int y, int width, int height,
                      std::uint32_t colour) const {
    const xcb_window_t id = xcb_generate_id(c);
    xcb_create_window(
        c, XCB_COPY_FROM_PARENT, id, screen->root, static_cast<std::int16_t>(x),
        static_cast<std::int16_t>(y), static_cast<std::uint16_t>(width),
        static_cast<std::uint16_t>(height), 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
        screen->root_visual, XCB_CW_BACK_PIXEL, &colour);
    return id;
  }

  // _NET_WM_STATE: add (1) or remove (0) `state`.
  void setState(xcb_window_t window, bool add, const char *state) const {
    xcb_client_message_event_t event{};
    event.response_type = XCB_CLIENT_MESSAGE;
    event.format = 32;
    event.window = window;
    event.type = atom("_NET_WM_STATE");
    event.data.data32[0] = add;
    event.data.data32[1] = atom(state);
    event.data.data32[3] = 1;
    xcb_send_event(c, 0, screen->root,
                   XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT |
                       XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY,
                   reinterpret_cast<const char *>(&event));
    xcb_flush(c);
  }
};

} // namespace

int main() {
  test::RootfulXwayland server("ludash-x11-session");
  std::string error;
  auto compositor = X11Compositor::create(server.connect(), {}, &error);
  CHECK(compositor);
  // Only one window manager.
  CHECK(!X11Compositor::create(server.connect(), {}, &error) &&
        error.find("Another window manager") != std::string::npos);
  X11Windows windows(*compositor);
  auto run = [&](const auto &done) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!done() && std::chrono::steady_clock::now() < deadline)
      CHECK(compositor->loop().dispatch(10));
    return done();
  };

  // The desktop reaches the screen.
  int presented = 0;
  auto onPresented = compositor->output().presented.connect(
      [&](const kwx::xproto::PresentTarget::Completion &c) {
        presented += c.presented;
      });
  CHECK(run([&] { return presented > 0; }));
  CHECK(compositor->layoutBox() == Rect(0, 0, 800, 600));
  CHECK(compositor->monitors().front() == Rect(0, 0, 800, 600));

  Client client{xcb_connect_to_fd(server.connect().release(), nullptr),
                nullptr};
  CHECK(!xcb_connection_has_error(client.c));
  client.screen = xcb_setup_roots_iterator(xcb_get_setup(client.c)).data;

  // A new window is centred and focused, and drawn.
  const xcb_window_t first = client.window(0, 0, 100, 80, 0xff336699);
  xcb_map_window(client.c, first);
  xcb_flush(client.c);
  kwx::x11::WindowManager &wm = compositor->windowManager();
  CHECK(run([&] {
    const auto *w = wm.find(first);
    return w && w->mapped() && w->focused() && w->x() == 350;
  }));
  kwx::x11::Window &one = *wm.find(first);
  CHECK(one.y() == 260 &&
        windows.node(one)->parent() == &compositor->layers().normal);
  auto screenshot =
      kwx::gfx::MemoryBuffer::create(800, 600, DRM_FORMAT_ABGR8888);
  const auto pixel = [&](int x, int y) {
    CHECK(compositor->graphics().read(compositor->sceneOutput(), *screenshot));
    const std::uint8_t *p =
        screenshot->data() + y * screenshot->stride() + x * 4;
    return std::uint32_t{p[0]} << 16 | std::uint32_t{p[1]} << 8 | p[2];
  };
  CHECK(run([&] { return pixel(400, 300) == 0x336699; }));
  // The desktop's background around it.
  CHECK(pixel(10, 10) == 0x0b1114);

  // A dock reserves the top; maximized windows keep below it.
  const xcb_window_t dock = client.window(0, 0, 800, 30, 0xff000000);
  const xcb_atom_t dockType = client.atom("_NET_WM_WINDOW_TYPE_DOCK");
  xcb_change_property(client.c, XCB_PROP_MODE_REPLACE, dock,
                      client.atom("_NET_WM_WINDOW_TYPE"), XCB_ATOM_ATOM, 32, 1,
                      &dockType);
  const std::uint32_t strut[] = {0, 0, 30, 0, 0, 0, 0, 0, 0, 799, 0, 0};
  xcb_change_property(client.c, XCB_PROP_MODE_REPLACE, dock,
                      client.atom("_NET_WM_STRUT_PARTIAL"), XCB_ATOM_CARDINAL,
                      32, 12, strut);
  xcb_map_window(client.c, dock);
  xcb_flush(client.c);
  CHECK(run([&] { return windows.workArea() == Rect(0, 30, 800, 570); }));
  const kwx::x11::Window &panel = *wm.find(dock);
  CHECK(windows.node(panel)->parent() == &compositor->layers().top &&
        one.focused());
  client.setState(first, true, "_NET_WM_STATE_MAXIMIZED_VERT");
  CHECK(run([&] { return one.maximized() && one.height() == 570; }));
  CHECK(one.x() == 0 && one.y() == 30 && one.width() == 800);

  // Fullscreen covers the monitor, above the dock; then it comes back.
  client.setState(first, true, "_NET_WM_STATE_FULLSCREEN");
  CHECK(run([&] { return one.fullscreen() && one.height() == 600; }));
  CHECK(windows.node(one)->parent() == &compositor->layers().fullscreen);
  client.setState(first, false, "_NET_WM_STATE_FULLSCREEN");
  CHECK(run([&] { return !one.fullscreen() && one.height() == 570; }));
  CHECK(windows.node(one)->parent() == &compositor->layers().normal);

  // Another window takes focus; a click gives it back to the first.
  const xcb_window_t second = client.window(0, 0, 200, 150, 0xff993366);
  xcb_map_window(client.c, second);
  xcb_flush(client.c);
  CHECK(run([&] {
    const auto *w = wm.find(second);
    return w && w->focused();
  }));
  CHECK(windows.windowAt(400, 300) == wm.find(second) &&
        windows.windowAt(10, 40) == &one);
  xcb_test_fake_input(client.c, XCB_MOTION_NOTIFY, 0, XCB_CURRENT_TIME,
                      client.screen->root, 10, 40, 0);
  xcb_test_fake_input(client.c, XCB_BUTTON_PRESS, 1, XCB_CURRENT_TIME,
                      client.screen->root, 0, 0, 0);
  xcb_test_fake_input(client.c, XCB_BUTTON_RELEASE, 1, XCB_CURRENT_TIME,
                      client.screen->root, 0, 0, 0);
  xcb_flush(client.c);
  CHECK(run([&] { return one.focused(); }));
  CHECK(windows.windowAt(400, 300) == &one);

  // Closing the focused window hands focus on.
  xcb_destroy_window(client.c, first);
  xcb_flush(client.c);
  CHECK(run([&] {
    const auto *w = wm.find(second);
    return !wm.find(first) && w && w->focused();
  }));

  // Night light, and pointer preferences on whatever devices there are.
  CHECK(compositor->setNightTemperature(3000) &&
        !compositor->setNightTemperature(2000));
  applyPointerPreferences(compositor->input(),
                          {{"mouseSpeed", 20}, {"mouseNaturalScroll", true}});

  xcb_disconnect(client.c);
  return 0;
}
