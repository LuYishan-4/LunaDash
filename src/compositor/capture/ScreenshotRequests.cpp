#include "compositor/capture/ScreenCapture.hpp"
#include "compositor/session/DesktopNotification.hpp"
#include "compositor/session/ShellLocation.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/wayland/WaylandCompositor.hpp"
#include "core/filesystem/FileIo.hpp"
#include "core/filesystem/XdgDirectories.hpp"
#include "core/log/Log.hpp"
#include "core/process/ExecutableLookup.hpp"

#include <chrono>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <string>
#include <utility>

namespace LunaDash {
namespace {
std::string captureTimestamp() {
  const auto now = std::chrono::system_clock::now();
  const auto milliseconds =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          now.time_since_epoch())
          .count();
  const auto time = std::chrono::system_clock::to_time_t(now);
  std::tm localTime{};
  localtime_r(&time, &localTime);
  std::ostringstream result;
  result << std::put_time(&localTime, "%Y%m%d-%H%M%S-")
         << std::setw(3) << std::setfill('0') << milliseconds % 1000;
  return result.str();
}

} // namespace

bool WaylandCompositor::saveScreenshot(const std::string &path) {
  if (!d || !d->server || !d->server->primaryOutput() ||
      !std::filesystem::path(path).is_absolute() ||
      fileExists(path) || screenCapture_->busy())
    return false;

  capture_.error.clear();
  d->scheduleFrames();
  std::string error;
  if (!screenCapture_->captureOutput(clientEnvironment_, path, &error)) {
    capture_.error = error;
    return false;
  }
  return true;
}

std::string WaylandCompositor::nextCapturePath() const {
  auto pictures = userDirectory("PICTURES");
  if (pictures.empty())
    pictures = homeDirectory() / "Pictures";
  const auto directory = (pictures / "Screenshots").string();
  if (!createDirectories(directory))
    return {};
  return directory + "/LunaDash-" + captureTimestamp() + ".png";
}

void WaylandCompositor::Impl::freezeScreen() {
  auto &all = layers();
  captureFreeze = std::make_unique<kwx::scene::Tree>(all.overlay);
  captureFreeze->setInput(false);
  captureFreeze->lowerToBottom();
  for (auto *layer : {&all.background, &all.bottom, &all.normal,
                      &all.animation, &all.overview, &all.top, &all.fullscreen})
    if (layer->enabled())
      captureFrozen.push_back(
          std::make_unique<kwx::scene::Snapshot>(*layer, *captureFreeze));
}

void WaylandCompositor::Impl::thawScreen() {
  captureFrozen.clear();
  captureFreeze.reset();
}

void WaylandCompositor::captureScreen() {
  if (screenCapture_->busy())
    return;
  capture_.error.clear();
  const std::string path = nextCapturePath();
  if (path.empty()) {
    capture_.error = "Could not create the screenshot directory.";
    return;
  }
  // The picture taken is the one frozen; whatever moves meanwhile shows again
  // the moment it is taken (onScreenCaptureFinished).
  d->freezeScreen();
  std::string error;
  if (!screenCapture_->selectRegion(clientEnvironment_, path, &error)) {
    d->thawScreen();
    capture_.error = error;
  }
}

void WaylandCompositor::onScreenCaptureFinished(const std::string &path,
                                                const std::string &error) {
  if (d)
    d->thawScreen();
  if (!path.empty()) {
    capture_.last = path;
    // The screenshot also goes on the clipboard.
    if (findExecutable("wl-copy").empty()) {
      logWarning("Screenshot saved, but wl-copy is not installed.");
    } else {
      spawn({"-c", "exec wl-copy --type image/png < \"$1\" >/dev/null 2>&1", "sh", path},
            "/bin/sh", [](const ProcessResult &result) {
              if (!result.success)
                logWarning("Screenshot saved, but copying it failed.");
            });
    }
  }
  capture_.error = error;
  sd_bus *bus = d ? d->mainLoop->sessionBus() : nullptr;
  if (!path.empty())
    sendDesktopNotification(bus, "Screenshot saved", path, "image-x-generic");
  else if (!error.empty())
    sendDesktopNotification(bus, "Screenshot failed", error, "dialog-error");
  if (d)
    d->schedulePointerRebase();
}

} // namespace LunaDash
