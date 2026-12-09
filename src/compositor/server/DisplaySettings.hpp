#pragma once

#include "compositor/server/DisplayServer.hpp"
#include "core/json/JsonAccess.hpp"

#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace LunaDash {

// The primary display's mode and scale as the settings app changes them. A
// change waits 15 seconds to be confirmed, which saves it, and otherwise
// reverts by itself.
class DisplaySettings {
public:
  explicit DisplaySettings(DisplayServer &server);
  DisplaySettings(const DisplaySettings &) = delete;
  DisplaySettings &operator=(const DisplaySettings &) = delete;

  // Rereads the sizes a windowed nested session offers.
  void reloadPreferences();
  // What the settings app offers: [{id, label}], ids WIDTHxHEIGHT@MILLIHZ.
  Json modes() const;
  // Applies {"mode": id, "scale": number} (either or both) pending
  // confirmation; false, with `error` set, when nothing changed.
  bool configure(const Json &changes, std::string *error);
  void confirm();
  void revert();
  // Resizes a windowed nested session to one of its offered sizes, at once.
  bool resize(const std::string &preset, std::string *error);
  // The primary display as the settings app shows it.
  Json snapshot() const;

private:
  // A windowed nested session offers sizes, not the window's one mode.
  bool offersSizes() const;
  void clearPending();

  DisplayServer &server_;
  std::vector<Size> virtualSizes_;
  DisplayServer::Output *pending_ = nullptr;
  kwx::wayland::SceneOutput::Config previous_;
  std::chrono::steady_clock::time_point deadline_;
  std::unique_ptr<kwx::EventLoop::Timer> revertTimer_;
  std::string error_;
  kwx::Signal<DisplayServer::Output &>::Connection outputRemoved_;
};

} // namespace LunaDash
