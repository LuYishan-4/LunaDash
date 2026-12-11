#include "compositor/server/X11Display.hpp"

#include "compositor/server/InputSeat.hpp"
#include "core/process/ExecutableLookup.hpp"
#include "core/process/ProcessRunner.hpp"

#include "krakenwx/gfx/CursorTheme.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <thread>

#include <spawn.h>
#include <sys/wait.h>

namespace LunaDash {

namespace {

using namespace std::chrono_literals;

constexpr auto kReapInterval = 250ms;

// Whether `client` exited (and is collected).
bool collected(pid_t client) {
  pid_t result = 0;
  do {
    result = ::waitpid(client, nullptr, WNOHANG);
  } while (result < 0 && errno == EINTR);
  return result == client || (result < 0 && errno == ECHILD);
}

} // namespace

std::unique_ptr<X11Display>
X11Display::create(DisplayServer &server, InputSeat &input,
                   std::map<std::string, std::string> environment,
                   kwx::wayland::XWaylandOptions options) {
  std::unique_ptr<X11Display> display(new X11Display(std::move(environment)));
  if (findExecutable(options.program).empty()) {
    display->error_ = "Install Xwayland for X11 applications.";
    return display;
  }
  display->xwayland_ = kwx::wayland::XWayland::create(
      server.display(), server.compositor(), std::move(options));
  if (!display->xwayland_) {
    display->error_ = "Could not open an X display.";
    return display;
  }
  display->xwayland_->setSeat(&input.seat());
  X11Display *raw = display.get();
  display->readyConnection_ = display->xwayland_->ready.connect([raw] {
    raw->ready_ = true;
    // The root window shows the arrow, as the desktop does.
    kwx::gfx::CursorTheme theme("", 0);
    const auto &frames = theme.find("default");
    if (frames.empty())
      return;
    const kwx::gfx::CursorImage &image = frames.front();
    auto pixels = image.buffer->beginAccess();
    if (!pixels)
      return;
    const int width = image.buffer->width(), height = image.buffer->height();
    std::vector<std::uint32_t> rows(static_cast<std::size_t>(width) * height);
    for (int y = 0; y < height; ++y)
      std::memcpy(rows.data() + static_cast<std::size_t>(y) * width,
                  static_cast<const std::uint8_t *>(pixels->data) +
                      static_cast<std::size_t>(y) * pixels->stride,
                  static_cast<std::size_t>(width) * 4);
    image.buffer->endAccess();
    raw->xwayland_->setCursor(rows.data(), width, height, image.hotspotX,
                              image.hotspotY);
  });
  display->reaper_ = server.loop().timer([raw] { raw->reapClients(); });
  return display;
}

X11Display::~X11Display() {
  // Applications get a moment to go, then are made to.
  for (const pid_t client : clients_)
    if (!collected(client))
      ::kill(client, SIGTERM);
  std::erase_if(clients_, collected);
  const auto deadline = std::chrono::steady_clock::now() + 800ms;
  while (!clients_.empty() && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(10ms);
    std::erase_if(clients_, collected);
  }
  for (const pid_t client : clients_) {
    ::kill(client, SIGKILL);
    while (::waitpid(client, nullptr, 0) < 0 && errno == EINTR) {
    }
  }
}

XWaylandSnapshot X11Display::snapshot() const {
  XWaylandSnapshot result;
  if (xwayland_) {
    result.display = xwayland_->displayName();
    result.running = ready_ || xwayland_->client();
  }
  result.available = xwayland_ != nullptr;
  result.selectionBridge = ready_;
  result.error = error_;
  return result;
}

void X11Display::applyEnvironment(
    std::map<std::string, std::string> &environment) const {
  environment.erase("XAUTHORITY");
  if (xwayland_)
    environment["DISPLAY"] = xwayland_->displayName();
  else
    environment.erase("DISPLAY");
}

void X11Display::reapClients() {
  std::erase_if(clients_, collected);
  if (!clients_.empty())
    reaper_->armAfter(kReapInterval);
}

bool X11Display::launch(const std::vector<std::string> &command,
                        std::string *error) {
  if (command.empty() || command.size() > 64 || command.front().empty()) {
    *error = "Enter an executable and its arguments.";
    return false;
  }
  const std::string executable = findExecutable(command.front());
  if (executable.empty()) {
    *error = "Executable not found: " + command.front();
    return false;
  }
  if (!xwayland_) {
    *error = error_;
    return false;
  }

  auto environment = environment_;
  applyEnvironment(environment);
  environment.erase("WAYLAND_DISPLAY");
  environment["QT_QPA_PLATFORM"] = "xcb";
  environment["GDK_BACKEND"] = "x11";
  environment["SDL_VIDEODRIVER"] = "x11";
  environment["_JAVA_AWT_WM_NONREPARENTING"] = "1";
  environment.erase("LIBGL_ALWAYS_SOFTWARE");

  std::vector<char *> arguments;
  arguments.push_back(const_cast<char *>(executable.c_str()));
  for (std::size_t index = 1; index < command.size(); ++index)
    arguments.push_back(const_cast<char *>(command[index].c_str()));
  arguments.push_back(nullptr);
  std::vector<std::string> entries;
  for (const auto &[name, value] : environment)
    entries.push_back(name + "=" + value);
  std::vector<char *> pointers;
  for (auto &entry : entries)
    pointers.push_back(entry.data());
  pointers.push_back(nullptr);

  pid_t process = 0;
  posix_spawnattr_t attributes;
  int status = initChildSpawnAttributes(attributes);
  if (status == 0) {
    status = ::posix_spawn(&process, executable.c_str(), nullptr, &attributes,
                           arguments.data(), pointers.data());
    ::posix_spawnattr_destroy(&attributes);
  }
  if (status != 0) {
    *error = "Could not launch X11 application: " +
             std::string(std::strerror(status));
    return false;
  }
  clients_.push_back(process);
  if (!reaper_->armed())
    reaper_->armAfter(kReapInterval);
  return true;
}

void applyXWaylandEnvironment(std::map<std::string, std::string> &environment,
                              const X11Display *display) {
  if (display) {
    display->applyEnvironment(environment);
  } else {
    environment.erase("DISPLAY");
    environment.erase("XAUTHORITY");
  }
}

} // namespace LunaDash
