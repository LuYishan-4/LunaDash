#pragma once

#include <krakenwx/core/EventLoop.hpp>

#include <cstdint>
#include <functional>
#include <list>
#include <memory>

typedef struct sd_bus sd_bus;

namespace LunaDash {

class BusConnection;

// The compositor's event loop, in either session.
class MainLoop {
public:
  // nullptr when the loop cannot be made.
  static std::unique_ptr<MainLoop> create();
  ~MainLoop();
  MainLoop(const MainLoop &) = delete;
  MainLoop &operator=(const MainLoop &) = delete;

  kwx::EventLoop &loop() { return *loop_; }
  // Dispatches this loop until stop(); returns stop()'s status.
  int run();
  void stop(int status);
  // The user's session bus, dispatched here; connects on first use. nullptr
  // when there is none.
  sd_bus *sessionBus();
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
  explicit MainLoop(std::unique_ptr<kwx::EventLoop> loop);

  std::unique_ptr<kwx::EventLoop> loop_;
  std::unique_ptr<BusConnection> sessionBus_;
  bool running_ = false;
  int status_ = 0;
  bool profile_ = false;
  Stats stats_;
  // A list: each callback finds its own timer by address.
  std::list<std::unique_ptr<kwx::EventLoop::Timer>> callbacks_;
};

} // namespace LunaDash
