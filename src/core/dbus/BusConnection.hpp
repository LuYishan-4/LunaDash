#pragma once

#include <krakenwx/core/EventLoop.hpp>

#include <cstdint>
#include <memory>

typedef struct sd_bus sd_bus;

namespace LunaDash {

// A D-Bus connection (sd-bus) dispatched in a KrakenWX event loop.
class BusConnection final {
public:
  // The user's session bus; nullptr when there is none.
  static std::unique_ptr<BusConnection> session(kwx::EventLoop &loop);
  ~BusConnection();
  BusConnection(const BusConnection &) = delete;
  BusConnection &operator=(const BusConnection &) = delete;

  sd_bus *bus() const { return bus_; }
  // False once the bus closed the connection.
  bool connected() const { return source_ != nullptr; }

private:
  BusConnection(kwx::EventLoop &loop, sd_bus *bus);
  void process();
  // Waits for what the bus waits for next, after handlers queued messages.
  void rearm();

  sd_bus *bus_;
  std::unique_ptr<kwx::EventLoop::Source> source_;
  std::unique_ptr<kwx::EventLoop::Timer> timer_;
  kwx::Signal<>::Connection beforeWait_;
  int events_ = -1;
  std::uint64_t timeout_ = 0;
};

} // namespace LunaDash
