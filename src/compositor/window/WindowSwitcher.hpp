#pragma once

#include "core/filesystem/TemporaryDirectory.hpp"
#include "core/json/JsonAccess.hpp"

#include <string>
#include <krakenwx/core/EventLoop.hpp>

#include <memory>

namespace LunaDash {
// Owns one selection session and its private, event-driven shell feedback file.
class WindowSwitcher final {
public:
  enum class Scope { Windows, Workspaces };
  explicit WindowSwitcher(kwx::EventLoop *eventLoop = nullptr);
  ~WindowSwitcher();
  void setChannelPath(const std::string &path);
  bool begin(const Json &windows, int focused, int direction,
             Scope scope = Scope::Workspaces);
  bool active() const;
  Scope scope() const;
  void step(int direction);
  bool select(int window);
  int finish(bool accept);
  void remove(int window);
  int serial() const;
  std::string thumbnailPath(int window) const;
  void setThumbnail(int serial, int window, const std::string &path);

private:
  std::string channelPath_;
  std::string lastPublished_;
  Json workspaces_ = Json::array();
  Scope scope_ = Scope::Workspaces;
  std::unique_ptr<kwx::EventLoop::Timer> feedbackTimer_;
  bool feedbackPending_ = false;
  int index_ = 0;
  int serial_ = 0;
  bool active_ = false;
  TemporaryDirectory captureDirectory_;
  void publish();
  Json snapshot() const;
  void writeSnapshot();
};
} // namespace LunaDash
