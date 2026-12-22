#include "core/dbus/BusConnection.hpp"

#include <systemd/sd-bus.h>

#include <chrono>
#include <limits>

namespace LunaDash {
namespace {
constexpr std::uint64_t kNever = std::numeric_limits<std::uint64_t>::max();
} // namespace

std::unique_ptr<BusConnection> BusConnection::session(kwx::EventLoop &loop) {
  sd_bus *bus = nullptr;
  if (sd_bus_open_user(&bus) < 0)
    return nullptr;
  auto connection =
      std::unique_ptr<BusConnection>(new BusConnection(loop, bus));
  if (!connection->connected())
    return nullptr;
  return connection;
}

BusConnection::BusConnection(kwx::EventLoop &loop, sd_bus *bus)
    : bus_(bus), timer_(loop.timer([this] { process(); })) {
  const int fd = sd_bus_get_fd(bus_);
  if (fd < 0 || !timer_)
    return;
  source_ = loop.watch(fd, 0, [this](std::uint32_t) { process(); });
  beforeWait_ = loop.beforeWait.connect([this] { rearm(); });
  rearm();
}

BusConnection::~BusConnection() {
  // The fd stays open until the loop stops watching it.
  source_.reset();
  sd_bus_flush_close_unref(bus_);
}

void BusConnection::process() {
  while (sd_bus_process(bus_, nullptr) > 0) {
  }
  rearm();
}

void BusConnection::rearm() {
  if (!source_)
    return;
  const int events = sd_bus_get_events(bus_);
  if (events < 0) {
    // Closed: a hung-up fd would wake the loop forever.
    source_.reset();
    timer_->disarm();
    beforeWait_.disconnect();
    return;
  }
  if (events != events_ && source_->setEvents(std::uint32_t(events)))
    events_ = events;
  std::uint64_t timeout = kNever;
  sd_bus_get_timeout(bus_, &timeout);
  if (timeout == timeout_ && (timer_->armed() || timeout == kNever))
    return;
  timeout_ = timeout;
  if (timeout == kNever)
    timer_->disarm();
  else
    timer_->armAt(std::chrono::microseconds(timeout));
}

} // namespace LunaDash
