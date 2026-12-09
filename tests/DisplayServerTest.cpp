#include "compositor/server/DisplayServer.hpp"

#include <glib.h>
#include <wayland-client.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      std::fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__,    \
                   #condition);                                                \
      std::exit(1);                                                            \
    }                                                                          \
  } while (0)

using namespace LunaDash;

int main() {
  DisplayServer::Options options;
  options.platform = "headless";
  options.outputSize = {640, 360};
  std::string error;
  auto server = DisplayServer::create(options, &error);
  if (!server)
    std::fprintf(stderr, "%s\n", error.c_str());
  CHECK(server && !server->nested() && server->outputs().empty());

  int added = 0;
  auto onAdded =
      server->outputAdded.connect([&](DisplayServer::Output &) { ++added; });
  int painted = 0;
  auto onPaint = server->beforePaint.connect(
      [&](DisplayServer::Output &, kwx::anim::Time) { ++painted; });
  CHECK(server->start("ludash-test-0", &error));
  // The socket is taken now.
  CHECK(!server->display().addSocket("ludash-test-0"));
  CHECK(added == 1 && server->primaryOutput());
  CHECK(server->primaryOutput()->area() == Rect(0, 0, 640, 360));
  CHECK(server->layoutBox() == Rect(0, 0, 640, 360));
  CHECK(painted == 1);

  // A client connects and round-trips while the loop runs; GLib sources run
  // in the same loop.
  std::atomic<bool> roundtrip = false;
  std::thread client([&] {
    wl_display *connection = wl_display_connect("ludash-test-0");
    if (connection) {
      roundtrip = wl_display_roundtrip(connection) >= 0;
      wl_display_disconnect(connection);
    }
  });
  bool glibRan = false;
  g_idle_add(
      [](gpointer ran) -> gboolean {
        *static_cast<bool *>(ran) = true;
        return G_SOURCE_REMOVE;
      },
      &glibRan);
  // A change on screen paints the next frame.
  kwx::scene::RectNode rect(server->layers().normal, 50, 50, {1, 1, 1, 1});
  bool stopped = false;
  std::function<void()> poll = [&] {
    if (roundtrip && glibRan && painted >= 2) {
      stopped = true;
      server->stop(7);
    } else {
      server->schedule(5, poll);
    }
  };
  CHECK(server->schedule(1, poll));
  CHECK(server->schedule(5000, [&] { server->stop(1); }));
  CHECK(server->run() == 7);
  client.join();
  CHECK(stopped && roundtrip && glibRan && painted >= 2);
}
