#include "compositor/server/DisplayServer.hpp"
#include "compositor/server/DisplaySettings.hpp"
#include "config/desktop/DesktopPreferenceStore.hpp"

#include "krakenwx/wayland/platform/headless/Headless.hpp"

#include <glib.h>
#include <wayland-client.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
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
  // Saved display settings start empty, and only in ctest's own folders.
  const char *config = std::getenv("XDG_CONFIG_HOME");
  CHECK(config && std::filesystem::path(config).filename() == "config" &&
        std::filesystem::path(config).parent_path().filename() == "tests");
  std::filesystem::remove_all(config);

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

  // Night light warms the colours through the output's encoding.
  auto &shown = server->primaryOutput()->shown().sceneOutput();
  CHECK(!shown.encoding());
  CHECK(!server->setNightTemperature(2000) &&
        server->setNightTemperature(4500));
  CHECK(shown.encoding() && shown.encoding()->matrix.m[0] == 1 &&
        shown.encoding()->matrix.m[4] < 1 &&
        shown.encoding()->matrix.m[8] < shown.encoding()->matrix.m[4]);
  CHECK(server->setNightTemperature(6500) && !shown.encoding());

  // Display settings: a change waits to be confirmed or reverted.
  DisplaySettings settings(*server);
  const Json modes = settings.modes();
  CHECK(modes.size() == 1 && modes[0]["id"] == "640x360@60000");
  CHECK(!settings.resize("800x600", &error));
  CHECK(!settings.configure({{"scale", 4}}, &error));
  CHECK(!settings.configure({{"mode", "1x1@1"}}, &error));
  CHECK(settings.configure({{"scale", 2}}, &error));
  CHECK(server->primaryOutput()->area() == Rect(0, 0, 320, 180));
  Json snapshot = settings.snapshot();
  CHECK(snapshot["pending"] == true && snapshot["revertSeconds"] == 15 &&
        snapshot["width"] == 320 && snapshot["pixelWidth"] == 640);
  CHECK(!settings.configure({{"scale", 1.5}}, &error));
  settings.revert();
  CHECK(server->primaryOutput()->area() == Rect(0, 0, 640, 360));
  CHECK(settings.snapshot()["pending"] == false);
  CHECK(
      settings.configure({{"scale", 1.5}, {"mode", "640x360@60000"}}, &error));
  settings.confirm();
  const auto name = server->primaryOutput()->output().name();
  CHECK(loadDisplaySettings(name).value("scale", 0.0) == 1.5);
  CHECK(settings.configure({{"scale", 1}}, &error));
  settings.revert();

  // Outputs sit left to right and move when one before them changes size;
  // the primary keeps the 1.5 scale confirmed above.
  CHECK(server->primaryOutput()->area() == Rect(0, 0, 427, 240));
  auto &headless =
      static_cast<kwx::wayland::headless::Platform &>(server->platform());
  headless.addOutput({300, 200, 60000, true},
                     server->graphics().renderFormats());
  CHECK(added == 2 && server->outputs().size() == 2);
  auto &second = *server->outputs()[1];
  CHECK(second.area() == Rect(427, 0, 300, 200));
  CHECK(second.global() && second.global()->info().x == 427 &&
        second.global()->info().logicalWidth == 300);
  CHECK(settings.configure({{"scale", 2}}, &error));
  CHECK(second.area().x() == 320 && second.global()->info().x == 320);
  CHECK(server->layoutBox() == Rect(0, 0, 620, 200));
  settings.revert();
  CHECK(second.area().x() == 427);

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
