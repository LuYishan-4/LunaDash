#include "Check.hpp"

#include "compositor/server/InputSeat.hpp"
#include "compositor/server/X11Display.hpp"

#include <xcb/xcb.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <thread>

#include <sys/socket.h>
#include <sys/un.h>

using namespace LunaDash;

namespace {

int connectSocket(const std::string &path) {
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  std::strncpy(address.sun_path, path.c_str(), sizeof address.sun_path - 1);
  const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  CHECK(::connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof address) ==
        0);
  return fd;
}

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
  InputSeat input(*server);
  CHECK(input.start(&error));
  CHECK(server->start("ludash-test-x11", &error));

  // A private X socket; Xwayland starts with the first X client.
  const std::string runtime = std::getenv("XDG_RUNTIME_DIR");
  std::filesystem::create_directories(runtime + "/x11");
  kwx::wayland::XWaylandOptions x;
  x.lazy = true;
  x.socketDirectory = runtime + "/x11";
  x.lockDirectory = runtime;
  x.abstractSocket = false;
  auto display = X11Display::create(
      *server, input,
      {{"PATH", std::getenv("PATH")}, {"WAYLAND_DISPLAY", "ludash-test-x11"}},
      x);
  CHECK(display && display->xwayland());
  const XWaylandSnapshot before = display->snapshot();
  CHECK(before.available && !before.running && before.error.empty());
  std::map<std::string, std::string> environment{{"DISPLAY", ":0"},
                                                 {"XAUTHORITY", "/x"}};
  display->applyEnvironment(environment);
  CHECK(environment.size() == 1 && environment["DISPLAY"] == before.display);

  int surfaces = 0;
  auto onSurface = display->xwayland()->newSurface.connect(
      [&](kwx::wayland::XWaylandSurface &) { ++surfaces; });

  std::atomic<bool> created{false}, done{false};
  std::thread clientThread([&] {
    xcb_connection_t *c = xcb_connect_to_fd(
        connectSocket(runtime + "/x11/X" + before.display.substr(1)), nullptr);
    CHECK(!xcb_connection_has_error(c));
    const xcb_screen_t *screen =
        xcb_setup_roots_iterator(xcb_get_setup(c)).data;
    const xcb_window_t window = xcb_generate_id(c);
    xcb_create_window(c, XCB_COPY_FROM_PARENT, window, screen->root, 10, 10,
                      100, 80, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
                      screen->root_visual, 0, nullptr);
    xcb_map_window(c, window);
    free(xcb_get_input_focus_reply(c, xcb_get_input_focus(c), nullptr));
    created = true;
    while (!done)
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    xcb_disconnect(c);
  });

  // The window manager sees the window.
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(20);
  while (!(created && surfaces > 0 && display->snapshot().selectionBridge) &&
         std::chrono::steady_clock::now() < deadline)
    CHECK(server->loop().dispatch(10));
  done = true;
  CHECK(created && surfaces > 0);
  const XWaylandSnapshot after = display->snapshot();
  CHECK(after.running && after.selectionBridge);

  // X11 applications start on the display.
  CHECK(display->launch({"true"}, &error));
  CHECK(!display->launch({"ludash-no-such-program"}, &error) &&
        error.starts_with("Executable not found"));
  while (clientThread.joinable()) {
    CHECK(server->loop().dispatch(10));
    clientThread.join();
  }
  return 0;
}
