#include "compositor/display/MainLoop.hpp"

#include "core/log/Log.hpp"
#include "core/log/StallTrace.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <glib.h>
#include <poll.h>

namespace LunaDash {

std::unique_ptr<MainLoop> MainLoop::create() {
  auto loop = kwx::EventLoop::create();
  if (!loop)
    return nullptr;
  return std::unique_ptr<MainLoop>(new MainLoop(std::move(loop)));
}

MainLoop::~MainLoop() = default;

int MainLoop::run() {
  running_ = true;
  GMainContext *context = g_main_context_default();
  const bool ownsContext = g_main_context_acquire(context);
  std::vector<GPollFD> glibDescriptors(16);
  std::vector<pollfd> descriptors;
  while (running_) {
    if (!loop_->dispatch(0)) {
      logCritical("LunaDash event dispatch failed.");
      status_ = 2;
      break;
    }
    if (!running_)
      break;
    gint maxPriority = 0;
    gint timeout = -1;
    gint glibCount = 0;
    if (ownsContext) {
      g_main_context_prepare(context, &maxPriority);
      while ((glibCount = g_main_context_query(
                  context, maxPriority, &timeout, glibDescriptors.data(),
                  static_cast<gint>(glibDescriptors.size()))) >
             static_cast<gint>(glibDescriptors.size()))
        glibDescriptors.resize(static_cast<std::size_t>(glibCount));
    }
    // What the handlers queued for clients leaves before the loop sleeps.
    loop_->beforeWait.emit();
    descriptors.clear();
    descriptors.push_back({loop_->fd(), POLLIN, 0});
    for (gint index = 0; index < glibCount; ++index) {
      const GPollFD &glib = glibDescriptors[static_cast<std::size_t>(index)];
      descriptors.push_back({glib.fd, static_cast<short>(glib.events), 0});
    }
    int result;
    do {
      result = ::poll(descriptors.data(), descriptors.size(), timeout);
    } while (result < 0 && errno == EINTR);
    if (result < 0) {
      logCritical("LunaDash could not poll its event loop.");
      status_ = 2;
      break;
    }
    if (ownsContext) {
      for (gint index = 0; index < glibCount; ++index)
        glibDescriptors[static_cast<std::size_t>(index)].revents =
            static_cast<gushort>(
                descriptors[static_cast<std::size_t>(index) + 1].revents);
      if (g_main_context_check(context, maxPriority, glibDescriptors.data(),
                               glibCount)) {
        StallTrace::beginDispatch();
        g_main_context_dispatch(context);
        StallTrace::endDispatch("GLib");
      }
    }
  }
  if (ownsContext)
    g_main_context_release(context);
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
    auto keep = std::move(run);
    std::erase_if(callbacks_, [slot](const auto &t) { return &t == slot; });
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
