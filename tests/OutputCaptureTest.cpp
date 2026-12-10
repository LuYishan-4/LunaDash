#include "TestClient.hpp"

#include "compositor/server/InputSeat.hpp"
#include "compositor/server/LayerSurfaces.hpp"
#include "compositor/server/OutputCapture.hpp"

#include "wlr-screencopy-unstable-v1-client-protocol.h"

using namespace LunaDash;

namespace {

struct Capture {
  std::uint32_t format = ~0u;
  std::uint32_t width = 0, height = 0, stride = 0;
  bool bufferDone = false;
  bool ready = false;
  bool failed = false;
};

const zwlr_screencopy_frame_v1_listener kFrame = {
    .buffer =
        [](void *data, zwlr_screencopy_frame_v1 *, std::uint32_t format,
           std::uint32_t width, std::uint32_t height, std::uint32_t stride) {
          auto *c = static_cast<Capture *>(data);
          if (format == WL_SHM_FORMAT_ARGB8888) {
            c->format = format;
            c->width = width;
            c->height = height;
            c->stride = stride;
          }
        },
    .flags = [](void *, zwlr_screencopy_frame_v1 *, std::uint32_t) {},
    .ready = [](void *data, zwlr_screencopy_frame_v1 *, std::uint32_t,
                std::uint32_t,
                std::uint32_t) { static_cast<Capture *>(data)->ready = true; },
    .failed =
        [](void *data, zwlr_screencopy_frame_v1 *) {
          static_cast<Capture *>(data)->failed = true;
        },
    .damage = [](void *, zwlr_screencopy_frame_v1 *, std::uint32_t,
                 std::uint32_t, std::uint32_t, std::uint32_t) {},
    .linux_dmabuf = [](void *, zwlr_screencopy_frame_v1 *, std::uint32_t,
                       std::uint32_t, std::uint32_t) {},
    .buffer_done =
        [](void *data, zwlr_screencopy_frame_v1 *) {
          static_cast<Capture *>(data)->bufferDone = true;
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
  auto capture = OutputCapture::create(*server, input.cursor().tree());
  CHECK(layers && capture && input.start(&error));
  CHECK(server->start("ludash-test-capture", &error));

  test::Steps steps;
  std::thread clientThread([&] {
    test::Client client("ludash-test-capture");
    test::LayerClient square(client, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY,
                             [](zwlr_layer_surface_v1 *l) {
                               zwlr_layer_surface_v1_set_anchor(
                                   l, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
                                          ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT);
                               zwlr_layer_surface_v1_set_size(l, 100, 100);
                               zwlr_layer_surface_v1_set_margin(l, 50, 0, 0,
                                                                50);
                             });
    square.map(client, 0xffff0000);

    auto *manager = client.keep(static_cast<zwlr_screencopy_manager_v1 *>(
        client.bind(zwlr_screencopy_manager_v1_interface, 3)));
    auto *output = client.keep(
        static_cast<wl_output *>(client.bind(wl_output_interface, 4)));
    Capture events;
    auto *frame = client.keep(
        zwlr_screencopy_manager_v1_capture_output(manager, 0, output));
    zwlr_screencopy_frame_v1_add_listener(frame, &kFrame, &events);
    while (!events.bufferDone)
      CHECK(client.roundtrip());
    CHECK(events.width == 640 && events.height == 360);

    // Into shared memory.
    const std::size_t size = std::size_t{events.stride} * events.height;
    const int fd = memfd_create("ludash-test-capture", MFD_CLOEXEC);
    CHECK(fd >= 0 && ftruncate(fd, static_cast<off_t>(size)) == 0);
    auto *pixels = static_cast<std::uint8_t *>(
        mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
    wl_shm_pool *pool =
        wl_shm_create_pool(client.shm, fd, static_cast<std::int32_t>(size));
    wl_buffer *buffer = client.keep(wl_shm_pool_create_buffer(
        pool, 0, static_cast<std::int32_t>(events.width),
        static_cast<std::int32_t>(events.height),
        static_cast<std::int32_t>(events.stride), WL_SHM_FORMAT_ARGB8888));
    wl_shm_pool_destroy(pool);
    close(fd);
    zwlr_screencopy_frame_v1_copy(frame, buffer);
    while (!events.ready && !events.failed)
      CHECK(client.roundtrip());
    CHECK(events.ready);

    const auto at = [&](int x, int y) {
      std::uint32_t pixel;
      std::memcpy(&pixel, pixels + y * events.stride + x * 4, 4);
      return pixel & 0xffffff;
    };
    // The red square where it is, the background around it.
    CHECK(at(100, 100) == 0xff0000);
    CHECK(at(10, 10) != 0xff0000 && at(10, 10) == at(600, 300));
    munmap(pixels, size);
    client.disconnect();
    steps.finished = true;
  });

  steps.serve(*server, [](int) {});
  clientThread.join();
  return 0;
}
