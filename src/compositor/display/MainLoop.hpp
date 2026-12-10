#pragma once

#include "krakenwx/core/EventLoop.hpp"

#include <cstdint>
#include <functional>
#include <list>
#include <memory>

namespace LunaDash {

// The compositor's event loop, with GLib's default main context (settings,
// D-Bus) dispatched in it, in either session.
class MainLoop {
public:
  // nullptr when the loop cannot be made.
  static std::unique_ptr<MainLoop> create();
  ~MainLoop();
  MainLoop(const MainLoop &) = delete;
  MainLoop &operator=(const MainLoop &) = delete;

  kwx::EventLoop &loop() { return *loop_; }
  // Dispatches this loop and GLib's until stop(); returns stop()'s status.
  int run();
  void stop(int status);
  // Runs `callback` once after `delayMilliseconds`.
  bool schedule(int delayMilliseconds, std::function<void()> callback);

  // How long dispatching the loop's handlers takes.
  struct Stats {
    std::uint64_t dispatches = 0;
    // Over 8 ms.
    std::uint64_t slow = 0;
    std::int64_t lastUsec = 0;
    std::int64_t maxUsec = 0;
  };
  const Stats &stats() const { return stats_; }
  // Logs every dispatch over 25 ms.
  void setProfile(bool profile) { profile_ = profile; }

private:
  explicit MainLoop(std::unique_ptr<kwx::EventLoop> loop)
      : loop_(std::move(loop)) {}

  std::unique_ptr<kwx::EventLoop> loop_;
  bool running_ = false;
  int status_ = 0;
  bool profile_ = false;
  Stats stats_;
  // A list: each callback finds its own timer by address.
  std::list<std::unique_ptr<kwx::EventLoop::Timer>> callbacks_;
};

} // namespace LunaDash
