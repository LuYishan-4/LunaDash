#include "compositor/wayland/WorkspaceProtocol.hpp"

#include "krakenwx/wayland/server/protocols/Workspace.hpp"

#include <algorithm>
#include <string>

namespace LunaDash {

namespace {

// ext_workspace_v1 values.
constexpr std::uint32_t groupCanCreate = 1;
constexpr std::uint32_t workspaceCanActivate = 1;
constexpr std::uint32_t stateActive = 1;

using Manager = kwx::wayland::WorkspaceManager;

} // namespace

WorkspaceProtocol::WorkspaceProtocol(kwx::wayland::Display &display,
                                     std::function<void(int)> activate,
                                     std::function<void()> create)
    : activate_(std::move(activate)), create_(std::move(create)),
      manager_(Manager::create(display)) {
  group_ = manager_->addGroup();
  group_->setCapabilities(groupCanCreate);
  using Requests = std::vector<Manager::Request>;
  committed_ = std::make_shared<kwx::Signal<const Requests &>::Connection>(
      manager_->committed.connect([this](const Requests &requests) {
        int target = -1;
        bool create = false;
        for (const auto &request : requests) {
          if (request.kind == Manager::Request::Create) {
            if (request.group == group_.get()) {
              create = true;
              target = -1;
            }
          } else if (request.kind == Manager::Request::Activate) {
            const auto found = std::ranges::find_if(
                workspaces_, [&](const auto &workspace) {
                  return workspace.get() == request.workspace;
                });
            if (found != workspaces_.end()) {
              target = static_cast<int>(found - workspaces_.begin());
              create = false;
            }
          }
        }
        if (create && create_)
          create_();
        else if (target >= 0 && target != active_ && activate_)
          activate_(target);
      }));
}

WorkspaceProtocol::~WorkspaceProtocol() {
  committed_.reset();
  workspaces_.clear();
  group_.reset();
}

void WorkspaceProtocol::update(
    int count, int active,
    const std::vector<kwx::wayland::OutputGlobal *> &outputs) {
  // The group forgets an output as it goes.
  for (auto *output : outputs)
    group_->outputEnter(*output);

  count = std::max(count, 0);
  while (static_cast<int>(workspaces_.size()) < count) {
    const auto index = static_cast<std::uint32_t>(workspaces_.size());
    auto workspace = manager_->addWorkspace();
    workspace->setName(std::to_string(index + 1));
    workspace->setCoordinates({index});
    workspace->setCapabilities(workspaceCanActivate);
    workspace->setGroup(group_.get());
    workspaces_.push_back(std::move(workspace));
  }
  workspaces_.resize(static_cast<std::size_t>(count));
  for (std::size_t i = 0; i < workspaces_.size(); ++i)
    workspaces_[i]->setState(static_cast<int>(i) == active ? stateActive : 0);
  active_ = active;
}

} // namespace LunaDash
