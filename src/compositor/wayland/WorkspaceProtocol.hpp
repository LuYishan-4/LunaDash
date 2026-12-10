#pragma once

#include "krakenwx/core/Signal.hpp"

#include <functional>
#include <memory>
#include <vector>

namespace kwx::wayland {
class Display;
class OutputGlobal;
class Workspace;
class WorkspaceGroup;
class WorkspaceManager;
} // namespace kwx::wayland

namespace LunaDash {

// The workspaces on ext_workspace_manager_v1: one group on every output,
// numbered workspaces a client can activate, and a new one it can ask for.
class WorkspaceProtocol final {
public:
  WorkspaceProtocol(kwx::wayland::Display &display,
                    std::function<void(int index)> activate,
                    std::function<void()> create);
  ~WorkspaceProtocol();
  WorkspaceProtocol(const WorkspaceProtocol &) = delete;
  WorkspaceProtocol &operator=(const WorkspaceProtocol &) = delete;

  void update(int count, int active,
              const std::vector<kwx::wayland::OutputGlobal *> &outputs);

private:
  std::function<void(int)> activate_;
  std::function<void()> create_;
  std::unique_ptr<kwx::wayland::WorkspaceManager> manager_;
  std::unique_ptr<kwx::wayland::WorkspaceGroup> group_;
  std::vector<std::unique_ptr<kwx::wayland::Workspace>> workspaces_;
  int active_ = -1;
  std::shared_ptr<void> committed_;
};

} // namespace LunaDash
