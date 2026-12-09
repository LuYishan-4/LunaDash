#pragma once

#include "krakenwx/core/EventLoop.hpp"

#include <functional>
#include <memory>
#include <vector>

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

private:
  explicit MainLoop(std::unique_ptr<kwx::EventLoop> loop)
      : loop_(std::move(loop)) {}

  std::unique_ptr<kwx::EventLoop> loop_;
  bool running_ = false;
  int status_ = 0;
  std::vector<std::unique_ptr<kwx::EventLoop::Timer>> callbacks_;
};

} // namespace LunaDash
