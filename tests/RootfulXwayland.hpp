#pragma once

#include "Check.hpp"

#include "krakenwx/gfx/Device.hpp"
#include "krakenwx/wayland/seat/Seat.hpp"
#include "krakenwx/wayland/server/Surface.hpp"
#include "krakenwx/wayland/server/XdgShell.hpp"
#include "krakenwx/wayland/server/protocols/LinuxDmabuf.hpp"

#include <drm_fourcc.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <future>
#include <string>
#include <thread>
#include <vector>

extern char **environ;

namespace LunaDash::test {

// A rootful Xwayland in a KrakenWX compositor on its own thread, as in
// KrakenWX's tests: an X server reachable only through a socket in the
// private runtime directory.
class RootfulXwayland {
public:
  explicit RootfulXwayland(const char *name) {
    host_ = std::thread([this] { runHost(); });
    const std::string waylandSocket = socket_.get_future().get();

    address_.sun_family = AF_UNIX;
    path_ = std::string(std::getenv("XDG_RUNTIME_DIR")) + "/" + name;
    std::strncpy(address_.sun_path, path_.c_str(),
                 sizeof address_.sun_path - 1);
    unlink(path_.c_str());
    kwx::UniqueFd listener(::socket(AF_UNIX, SOCK_STREAM, 0));
    CHECK(::bind(listener.get(), reinterpret_cast<sockaddr *>(&address_),
                 sizeof address_) == 0 &&
          ::listen(listener.get(), 8) == 0);
    int ready[2];
    CHECK(pipe(ready) == 0);
    const std::string listenFd = std::to_string(listener.get());
    const std::string displayFd = std::to_string(ready[1]);
    std::vector<std::string> env;
    for (char **e = environ; *e; ++e)
      if (std::strncmp(*e, "WAYLAND_DISPLAY=", 16) != 0)
        env.emplace_back(*e);
    env.push_back("WAYLAND_DISPLAY=" + waylandSocket);
    std::vector<char *> envp;
    for (auto &e : env)
      envp.push_back(e.data());
    envp.push_back(nullptr);
    const char *argv[] = {"Xwayland",   ":97",
                          "-geometry",  "800x600",
                          "-nolock",    "-noreset",
                          "-nolisten",  "tcp",
                          "-nolisten",  "unix",
                          "-nolisten",  "local",
                          "-listenfd",  listenFd.c_str(),
                          "-displayfd", displayFd.c_str(),
                          nullptr};
    pid_ = fork();
    if (pid_ == 0) {
      execvpe("Xwayland", const_cast<char **>(argv), envp.data());
      _exit(127);
    }
    close(ready[1]);
    pollfd wait{ready[0], POLLIN, 0};
    char number[16] = {};
    CHECK(poll(&wait, 1, 10000) == 1 && read(ready[0], number, 15) > 0);
    close(ready[0]);
  }

  ~RootfulXwayland() {
    kill(pid_, SIGTERM);
    waitpid(pid_, nullptr, 0);
    unlink(path_.c_str());
    stop_ = true;
    host_.join();
  }

  RootfulXwayland(const RootfulXwayland &) = delete;
  RootfulXwayland &operator=(const RootfulXwayland &) = delete;

  // A new connection to the X server.
  kwx::UniqueFd connect() const {
    kwx::UniqueFd fd(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
    CHECK(::connect(fd.get(), reinterpret_cast<const sockaddr *>(&address_),
                    sizeof address_) == 0);
    return fd;
  }

private:
  void runHost() {
    using namespace kwx::wayland;
    using kwx::EventLoop, kwx::Signal, kwx::UniqueFd;
    namespace gfx = kwx::gfx;
    auto loop = EventLoop::create();
    auto display = Display::create(*loop);
    auto compositor = Compositor::create(
        *display, {DRM_FORMAT_ARGB8888, DRM_FORMAT_XRGB8888});
    auto device = gfx::Device::openRenderNode();
    CHECK(compositor && device);
    // NVIDIA allocates no linear buffers: the host offers what it can make.
    gfx::FormatSet formats;
    for (const std::uint32_t format :
         {DRM_FORMAT_ARGB8888, DRM_FORMAT_XRGB8888, DRM_FORMAT_ABGR8888,
          DRM_FORMAT_XBGR8888})
      if (auto probe =
              device->allocate(16, 16, format, {}, gfx::Device::Render))
        formats.add(format, probe->dmabuf()->modifier);
    auto dmabufs = LinuxDmabuf::create(*display, device->id(), formats,
                                       [](const auto &) { return true; });
    auto shell = XdgShell::create(*display);
    auto seat = Seat::create(*display, "host");
    CHECK(dmabufs && shell && seat);
    seat->setCapabilities(Seat::Pointer | Seat::KeyboardCap);
    std::vector<Signal<>::Connection> connections;
    auto toplevels = shell->newToplevel.connect([&](XdgToplevel &t) {
      connections.push_back(
          t.xdgSurface().initialCommit.connect([&t] { t.configure({}); }));
      Surface &surface = t.xdgSurface().surface();
      connections.push_back(
          surface.committed.connect([s = &surface] { s->sendFrameDone(0); }));
    });
    socket_.set_value(display->addSocket());
    while (!stop_)
      loop->dispatch(5);
  }

  std::thread host_;
  std::promise<std::string> socket_;
  std::atomic<bool> stop_{false};
  sockaddr_un address_{};
  std::string path_;
  pid_t pid_ = -1;
};

} // namespace LunaDash::test
