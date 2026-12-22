#include "compositor/display/MainLoop.hpp"

#include "core/dbus/BusConnection.hpp"
#include "core/log/Log.hpp"
#include "core/log/StallTrace.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <poll.h>

namespace LunaDash {

std::unique_ptr<MainLoop> MainLoop::create() {
  auto loop = kwx::EventLoop::create();
  if (!loop)
    return nullptr;
  return std::unique_ptr<MainLoop>(new MainLoop(std::move(loop)));
}

MainLoop::MainLoop(std::unique_ptr<kwx::EventLoop> loop)
    : loop_(std::move(loop)) {}

MainLoop::~MainLoop() = default;

sd_bus *MainLoop::sessionBus() {
  if (!sessionBus_ || !sessionBus_->connected())
    sessionBus_ = BusConnection::session(*loop_);
  return sessionBus_ ? sessionBus_->bus() : nullptr;
}

int MainLoop::run() {
  running_ = true;
  while (running_) {
    const auto started = std::chrono::steady_clock::now();
    StallTrace::beginDispatch();
    const bool dispatched = loop_->dispatch(0);
    StallTrace::endDispatch("wayland");
    if (!dispatched) {
      logCritical("LunaDash event dispatch failed.");
      status_ = 2;
      break;
    }
    ++stats_.dispatches;
    stats_.lastUsec = std::chrono::duration_cast<std::chrono::microseconds>(
                          std::chrono::steady_clock::now() - started)
                          .count();
    stats_.maxUsec = std::max(stats_.maxUsec, stats_.lastUsec);
    if (stats_.lastUsec >= 8000)
      ++stats_.slow;
    if (profile_ && stats_.lastUsec > 25000)
      logWarning("LunaDash event-loop dispatch: %.3f ms",
                 static_cast<double>(stats_.lastUsec) / 1000.0);
    if (!running_)
      break;
    // What the handlers queued for clients leaves before the loop sleeps.
    loop_->beforeWait.emit();
    pollfd descriptor{loop_->fd(), POLLIN, 0};
    int result;
    do {
      result = ::poll(&descriptor, 1, -1);
    } while (result < 0 && errno == EINTR);
    if (result < 0) {
      logCritical("LunaDash could not poll its event loop.");
      status_ = 2;
      break;
    }
  }
  return status_;
}

void MainLoop::stop(int status) {
  status_ = status;
  running_ = false;
}

bool MainLoop::schedule(int delayMilliseconds, std::function<void()> callback) {
  if (!callback)
    return false;
  auto *slot = &callbacks_.emplace_back();
  auto timer = loop_->timer([this, slot, run = std::move(callback)] {
    // The timer goes before the callback runs: it may schedule more.
    auto keep = run;
    callbacks_.remove_if([slot](const auto &t) { return &t == slot; });
    keep();
  });
  if (!timer) {
    callbacks_.pop_back();
    logCritical("Could not schedule a compositor event-loop callback.");
    return false;
  }
  timer->armAfter(std::chrono::milliseconds(std::max(1, delayMilliseconds)));
  *slot = std::move(timer);
  return true;
}

} // namespace LunaDash
