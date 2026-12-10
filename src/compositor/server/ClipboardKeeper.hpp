#pragma once

#include "compositor/server/DisplayServer.hpp"
#include "krakenwx/wayland/seat/Seat.hpp"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace LunaDash {

// Keeps what is copied after the application that copied it quits: each new
// clipboard selection is read in every type it offers (up to 64 MiB in
// all, within 10 seconds), and a copy the compositor owns takes its place.
class ClipboardKeeper {
public:
  ClipboardKeeper(kwx::EventLoop &loop, kwx::wayland::Seat &seat);
  ~ClipboardKeeper();
  ClipboardKeeper(const ClipboardKeeper &) = delete;
  ClipboardKeeper &operator=(const ClipboardKeeper &) = delete;

private:
  class Kept;
  struct Capture;
  struct Write;

  void selectionChanged();
  void read(Capture &capture, std::size_t index);
  void finish();
  void cancel();
  void send(const std::string &mime, kwx::UniqueFd fd);
  void write(Write &write);

  kwx::EventLoop &loop_;
  kwx::wayland::Seat &seat_;
  std::unique_ptr<Capture> capture_;
  std::unique_ptr<Kept> kept_;
  std::vector<std::unique_ptr<Write>> writes_;
  kwx::Signal<>::Connection selectionChanged_;
};

} // namespace LunaDash
