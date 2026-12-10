#include <gdk-pixbuf/gdk-pixbuf.h>

#include "compositor/client/ClientWindow.hpp"
#include "compositor/client/ClientWindowControl.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/window/WindowRules.hpp"
#include "compositor/window/WindowSwitcher.hpp"
#include "compositor/window/WindowTemplate.hpp"
#include "compositor/window/animation/WindowAnimation.hpp"
#include "config/desktop/DesktopPreferences.hpp"
#include <algorithm>
#include <drm_fourcc.h>
#include <krakenwx/gfx/Buffer.hpp>
#include <krakenwx/scene/Graphics.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <future>
#include <memory>
#include <utility>
#include <vector>

namespace LunaDash {
struct WaylandCompositor::ThumbnailWriteState {
  std::future<bool> result;
  int serial = 0;
  int window = 0;
  std::string path;
  std::vector<int> remaining;
};

int WaylandCompositor::workspaceCount() const {

  constexpr int kMaximumWorkspaces = 100;
  int last = -1;
  for (const auto &client : clients_)
    if (!client->utility && (client->state.mapped || client->layout.pending))
      last = std::max(last, client->state.workspace);

  return std::clamp(std::max(last + 2, workspace_ + 1), 1, kMaximumWorkspaces);
}
void WaylandCompositor::compactWorkspaces() {
  std::vector<bool> occupied;
  for (const auto &client : clients_) {
    if (client->utility || !(client->state.mapped || client->layout.pending))
      continue;
    if (client->state.workspace >= static_cast<int>(occupied.size()))
      occupied.resize(static_cast<std::size_t>(client->state.workspace) + 1,
                      false);
    occupied[static_cast<std::size_t>(client->state.workspace)] = true;
  }
  int span = static_cast<int>(occupied.size());
  for (int workspace = span - 1; workspace-- > 0;) {
    if (occupied[static_cast<std::size_t>(workspace)] || workspace == workspace_)
      continue;
    --span;
    windowLayout_->removeWorkspace(workspace);
    overviewWorkspaceRemoved(workspace);
    for (const auto &client : clients_)
      if (client->state.workspace > workspace)
        --client->state.workspace;
    if (workspace_ > workspace)
      --workspace_;
  }
  // An empty current workspace far past the others moves next to them.
  workspace_ = std::min(workspace_, span);
}
void WaylandCompositor::selectWorkspace(int workspace) {
  if (workspace < 0)
    return;
  workspace = std::min(workspace, workspaceCount() - 1);
  if (workspace != workspace_ && windowSwitcher_->active() &&
      windowSwitcher_->scope() == WindowSwitcher::Scope::Windows)
    windowSwitcher_->finish(false);
  if (workspace != workspace_)
    workspaceSlide_ = workspace > workspace_ ? 1 : -1;
  workspace_ = workspace;
  overview_.viewDragged = false;
  arrange();
  synchronizeWindowFocus();
}
void WaylandCompositor::activateTask(int window) {
  for (const auto &client : clients_) {
    if (client->id != window || !client->state.mapped || client->utility)
      continue;
    const bool restore = client.get() == focused_ &&
                         client->state.workspace == workspace_ &&
                         client->state.maximized;
    selectWorkspace(client->state.workspace);
    client->state.minimized = false;
    setClientMinimizedHint(client.get(), false);
    windowLayout_->setMinimized(window, false);
    if (windowTemplate_ &&
        windowActivationTogglesMaximize(*windowTemplate_, *client))
      setMaximized(client.get(), !restore);
    windowLayout_->focus(window);
    arrange();
    focus(client.get());
    return;
  }
}
void WaylandCompositor::beginWindowSwitch(int direction, bool workspaces) {
  const auto scope = workspaces ? WindowSwitcher::Scope::Workspaces
                               : WindowSwitcher::Scope::Windows;
  if (windowSwitcher_->active() && windowSwitcher_->scope() != scope)
    finishWindowSwitch(false);
  if (windowSwitcher_->active()) {
    windowSwitcher_->step(direction);
    return;
  }
  if (d->pointerWindow)
    d->finishWindowPointer(false);
  Json choices = Json::array();
  std::vector<int> capture;
  const auto area = workArea();
  if (!workspaces) {
    // Every window in the taskbar, with its picture: the current workspace
    // first, then the others in order. Choosing one switches to its
    // workspace; a window elsewhere still has its last buffer.
    const auto add = [&](int workspace) {
      for (const auto &client : clients_) {
        if (!client->state.mapped || client->utility ||
            client->state.workspace != workspace)
          continue;
        choices.push_back(describeClient(*client));
        capture.push_back(client->id);
      }
    };
    add(workspace_);
    for (int workspace = 0; workspace < workspaceCount(); ++workspace)
      if (workspace != workspace_)
        add(workspace);
    if (windowSwitcher_->begin(choices, focused_ ? focused_->id : 0, direction,
                               scope)) {
      const int serial = windowSwitcher_->serial();
      d->scheduleCallback(0, [this, serial, capture] {
        captureWorkspaceThumbnail(serial, capture);
      });
    }
    return;
  }
  for (int workspace = 0; workspace < workspaceCount(); ++workspace) {
    Json windows = Json::array();
    Rect bounds = area;
    const auto placements = windowLayout_->presentation(workspace, area);
    for (const auto &client : clients_) {
      if (!client->state.mapped || client->utility ||
          client->state.workspace != workspace)
        continue;
      Rect geometry = client->layout.geometry;
      for (const auto &placement : placements)
        if (placement.window == static_cast<LayoutWindowId>(client->id) &&
            !placement.minimized)
          geometry = placement.geometry;
      if (!client->state.minimized && !client->layout.hiddenByMaximize)
        bounds = bounds.united(geometry);
      windows.push_back(
          Json::object({{"id", client->id},
                        {"title", client->title},
                        {"appId", client->appId},
                        {"icon", client->iconName},
                        {"iconFile", client->iconFile},
                        {"x", geometry.x() - area.x()},
                        {"y", geometry.y() - area.y()},
                        {"width", geometry.width()},
                        {"height", geometry.height()},
                        {"minimized", client->state.minimized},
                        {"hiddenByMaximize", client->layout.hiddenByMaximize},
                        {"focused", focused_ == client.get()}}));
      if (!client->state.minimized && !client->layout.hiddenByMaximize)
        capture.push_back(client->id);
    }
    for (auto &window : windows) {
      if (!window.is_object())
        window = Json::object();
      window["x"] = jsonInt(window, "x") + area.x() - bounds.x();
      window["y"] = jsonInt(window, "y") + area.y() - bounds.y();
    }
    choices.push_back(Json::object({{"id", workspace + 1},
                                  {"windows", windows},
                                  {"width", bounds.width()},
                                  {"height", bounds.height()}}));
  }
  windowSwitcher_->begin(choices, workspace_ + 1, direction, scope);
  const int serial = windowSwitcher_->serial();
  d->scheduleCallback(0, [this, serial, capture] {
    captureWorkspaceThumbnail(serial, capture);
  });
}
void WaylandCompositor::captureWorkspaceThumbnail(int serial,
                                                  std::vector<int> windows) {
  if (thumbnailWrite_) {
    if (thumbnailWrite_->serial != serial) {
      queuedThumbnailSerial_ = serial;
      queuedThumbnailWindows_ = std::move(windows);
    }
    return;
  }
  if (!windowSwitcher_->active() || serial != windowSwitcher_->serial() ||
      windows.empty())
    return;
  const int id = windows.front();
  windows.erase(windows.begin());
  auto found =
      std::find_if(clients_.begin(), clients_.end(), [id](const auto &client) {
        return client->id == id && client->state.mapped;
      });
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> pixels;
  bool captured = false;
  auto *content =
      found != clients_.end() ? (*found)->scene.content() : nullptr;
  if (content && d->server) {
    const auto bounds = content->contentBounds();
    const double sourceWidth = std::max(1.0f, bounds.width);
    const double sourceHeight = std::max(1.0f, bounds.height);
    const double scale =
        std::min({1.0, 480.0 / sourceWidth, 300.0 / sourceHeight});
    width = std::max(1, static_cast<int>(sourceWidth * scale));
    height = std::max(1, static_cast<int>(sourceHeight * scale));
    auto image =
        kwx::gfx::MemoryBuffer::create(width, height, DRM_FORMAT_ABGR8888);
    captured = image && d->server->graphics().capture(*content, *image);
    if (captured) {
      // Premultiplied RGBA rows to the straight RGBA a pixbuf takes.
      pixels.resize(static_cast<std::size_t>(width) * height * 4);
      for (int y = 0; y < height; ++y) {
        const std::uint8_t *row = image->data() + y * image->stride();
        std::uint8_t *out = pixels.data() + static_cast<std::size_t>(y) * width * 4;
        for (int x = 0; x < width * 4; x += 4) {
          const unsigned alpha = row[x + 3];
          for (int c = 0; c < 3; ++c)
            out[x + c] = alpha ? static_cast<std::uint8_t>(
                                     std::min(255u, row[x + c] * 255u / alpha))
                               : 0;
          out[x + 3] = static_cast<std::uint8_t>(alpha);
        }
      }
    }
  }
  if (!captured) {
    d->scheduleCallback(16, [this, serial, windows] {
      captureWorkspaceThumbnail(serial, windows);
    });
    return;
  }
  const std::string path = windowSwitcher_->thumbnailPath(id);
  auto write = std::make_shared<ThumbnailWriteState>();
  write->serial = serial;
  write->window = id;
  write->path = path;
  write->remaining = std::move(windows);
  try {
    auto image = std::make_shared<std::vector<std::uint8_t>>(
        std::move(pixels));
    write->result = std::async(std::launch::async, [image, path, width,
                                                    height] {
      auto *pixbuf = gdk_pixbuf_new_from_data(
          image->data(), GDK_COLORSPACE_RGB, TRUE, 8, width, height, width * 4,
          nullptr, nullptr);
      if (!pixbuf)
        return false;
      GError *error = nullptr;
      const bool saved = gdk_pixbuf_save(pixbuf, path.c_str(),
                                         "png", &error, nullptr);
      g_object_unref(pixbuf);
      if (error)
        g_error_free(error);
      return saved;
    });
  } catch (...) {
    d->scheduleCallback(16, [this, serial, remaining = write->remaining] {
      captureWorkspaceThumbnail(serial, remaining);
    });
    return;
  }
  thumbnailWrite_ = std::move(write);
  d->scheduleCallback(0, [this] { pollThumbnailWrite(); });
}

void WaylandCompositor::pollThumbnailWrite() {
  if (!thumbnailWrite_)
    return;
  if (thumbnailWrite_->result.wait_for(std::chrono::seconds(0)) !=
      std::future_status::ready) {
    d->scheduleCallback(2, [this] { pollThumbnailWrite(); });
    return;
  }

  const auto completed = std::move(thumbnailWrite_);
  bool saved = false;
  try {
    saved = completed->result.get();
  } catch (...) {
  }
  const bool current = windowSwitcher_->active() &&
                       completed->serial == windowSwitcher_->serial();
  if (saved && current)
    windowSwitcher_->setThumbnail(completed->serial, completed->window,
                                   completed->path);
  else if (saved) {
    std::error_code error;
    std::filesystem::remove(completed->path, error);
  }

  if (queuedThumbnailSerial_ != 0) {
    const int serial = std::exchange(queuedThumbnailSerial_, 0);
    auto queued = std::move(queuedThumbnailWindows_);
    queuedThumbnailWindows_.clear();
    d->scheduleCallback(16, [this, serial, queued = std::move(queued)] {
      captureWorkspaceThumbnail(serial, queued);
    });
    return;
  }

  if (current) {
    d->scheduleCallback(16, [this, serial = completed->serial,
                              remaining = std::move(completed->remaining)] {
      captureWorkspaceThumbnail(serial, remaining);
    });
  }
}
void WaylandCompositor::finishWindowSwitch(bool accept) {
  const auto scope = windowSwitcher_->scope();
  const int target = windowSwitcher_->finish(accept);
  if (!target)
    return;
  if (scope == WindowSwitcher::Scope::Workspaces) {
    selectWorkspace(target - 1);
    return;
  }
  // Alt+Tab focuses, never toggles maximization like a taskbar activation.
  for (const auto &client : clients_) {
    if (client->id != target || !client->state.mapped || client->utility)
      continue;
    if (client->state.workspace != workspace_)
      selectWorkspace(client->state.workspace);
    client->state.minimized = false;
    setClientMinimizedHint(client.get(), false);
    windowLayout_->setMinimized(target, false);
    windowLayout_->focus(target);
    arrange();
    focus(client.get());
    return;
  }
}
} // namespace LunaDash
