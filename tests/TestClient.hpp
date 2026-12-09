#pragma once

// A Wayland client on its own thread, stepping in lockstep with the server.
#include "Check.hpp"

#include "compositor/server/DisplayServer.hpp"

#include "xdg-shell-client-protocol.h"
// The layer shell names a parameter `namespace`.
#define namespace nameSpace
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace

#include <wayland-client.h>

#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <functional>
#include <thread>
#include <type_traits>
#include <vector>

namespace LunaDash::test {

// The client runs a step, then waits until the server checked it.
struct Steps {
  std::atomic<int> done{0};
  std::atomic<int> checked{0};
  std::atomic<bool> finished{false};

  void reached(int step) {
    done = step;
    while (checked < step)
      std::this_thread::yield();
  }

  // Dispatches the server, running `check` for each step the client reached.
  void serve(DisplayServer &server, const std::function<void(int)> &check) {
    while (!finished) {
      CHECK(server.loop().dispatch(10));
      if (const int step = done; step > checked) {
        check(step);
        checked = step;
      }
    }
  }
};

struct Client {
  wl_display *display = nullptr;
  wl_compositor *compositor = nullptr;
  wl_shm *shm = nullptr;
  wl_seat *seat = nullptr;
  xdg_wm_base *wmBase = nullptr;
  zwlr_layer_shell_v1 *layerShell = nullptr;
  // Destroyed before disconnecting.
  std::vector<void *> proxies;

  explicit Client(const char *socket) {
    display = wl_display_connect(socket);
    CHECK(display);
    static const wl_registry_listener kRegistry = {
        .global =
            [](void *data, wl_registry *registry, std::uint32_t name,
               const char *interface, std::uint32_t version) {
              auto *self = static_cast<Client *>(data);
              auto bind = [&](auto *&to, const wl_interface &type,
                              std::uint32_t want) {
                if (std::strcmp(interface, type.name) == 0)
                  to = self->keep(
                      static_cast<std::remove_reference_t<decltype(to)>>(
                          wl_registry_bind(registry, name, &type,
                                           std::min(version, want))));
              };
              bind(self->compositor, wl_compositor_interface, 6);
              bind(self->shm, wl_shm_interface, 1);
              bind(self->seat, wl_seat_interface, 9);
              bind(self->wmBase, xdg_wm_base_interface, 6);
              bind(self->layerShell, zwlr_layer_shell_v1_interface, 4);
            },
        .global_remove = [](void *, wl_registry *, std::uint32_t) {},
    };
    wl_registry_add_listener(keep(wl_display_get_registry(display)), &kRegistry,
                             this);
    wl_display_roundtrip(display);
  }

  // Binds a global the constructor does not; not kept.
  void *bind(const wl_interface &type, std::uint32_t version) {
    struct Find {
      const wl_interface *type;
      std::uint32_t version;
      void *proxy = nullptr;
    } find{&type, version};
    static const wl_registry_listener kFind = {
        .global =
            [](void *data, wl_registry *registry, std::uint32_t name,
               const char *interface, std::uint32_t offered) {
              auto *f = static_cast<Find *>(data);
              if (!f->proxy && std::strcmp(interface, f->type->name) == 0)
                f->proxy = wl_registry_bind(registry, name, f->type,
                                            std::min(offered, f->version));
            },
        .global_remove = [](void *, wl_registry *, std::uint32_t) {},
    };
    wl_registry *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &kFind, &find);
    wl_display_roundtrip(display);
    wl_registry_destroy(registry);
    CHECK(find.proxy);
    return find.proxy;
  }

  template <typename T> T *keep(T *proxy) {
    proxies.push_back(proxy);
    return proxy;
  }
  // Destroys `proxy` now rather than at the end.
  template <typename T> void drop(T *proxy) {
    std::erase(proxies, static_cast<void *>(proxy));
  }

  bool roundtrip() { return wl_display_roundtrip(display) >= 0; }

  void disconnect() {
    for (auto it = proxies.rbegin(); it != proxies.rend(); ++it)
      wl_proxy_destroy(static_cast<wl_proxy *>(*it));
    wl_display_disconnect(display);
  }

  wl_buffer *buffer(int width, int height, std::uint32_t argb) {
    const int stride = width * 4, size = stride * height;
    const int fd = memfd_create("ludash-test", MFD_CLOEXEC);
    CHECK(fd >= 0 && ftruncate(fd, size) == 0);
    auto *pixels = static_cast<std::uint32_t *>(
        mmap(nullptr, static_cast<std::size_t>(size), PROT_READ | PROT_WRITE,
             MAP_SHARED, fd, 0));
    std::fill_n(pixels, width * height, argb);
    munmap(pixels, static_cast<std::size_t>(size));
    wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    wl_buffer *buffer = wl_shm_pool_create_buffer(
        pool, 0, width, height, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    return keep(buffer);
  }
};

// A layer surface and the configures it got.
struct LayerClient {
  wl_surface *surface = nullptr;
  zwlr_layer_surface_v1 *layer = nullptr;
  std::uint32_t serial = 0;
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  bool closed = false;

  // Creates it and makes its initial commit; `setup` sets its state first.
  LayerClient(Client &client, std::uint32_t which,
              const std::function<void(zwlr_layer_surface_v1 *)> &setup) {
    surface = client.keep(wl_compositor_create_surface(client.compositor));
    layer = client.keep(zwlr_layer_shell_v1_get_layer_surface(
        client.layerShell, surface, nullptr, which, "test"));
    static const zwlr_layer_surface_v1_listener kListener = {
        .configure =
            [](void *data, zwlr_layer_surface_v1 *, std::uint32_t serial,
               std::uint32_t width, std::uint32_t height) {
              auto *self = static_cast<LayerClient *>(data);
              self->serial = serial;
              self->width = width;
              self->height = height;
            },
        .closed =
            [](void *data, zwlr_layer_surface_v1 *) {
              static_cast<LayerClient *>(data)->closed = true;
            },
    };
    zwlr_layer_surface_v1_add_listener(layer, &kListener, this);
    setup(layer);
    wl_surface_commit(surface);
    CHECK(client.roundtrip());
  }

  // Acknowledges the last configure and shows a buffer of its size.
  void map(Client &client, std::uint32_t argb) {
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    wl_surface_attach(
        surface,
        client.buffer(static_cast<int>(width), static_cast<int>(height), argb),
        0, 0);
    wl_surface_commit(surface);
    CHECK(client.roundtrip());
  }
};

} // namespace LunaDash::test
