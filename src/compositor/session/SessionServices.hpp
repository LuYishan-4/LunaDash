#pragma once

#include "core/process/ProcessRunner.hpp"

#include <functional>
#include <string>
#include <vector>

namespace LunaDash {

class SessionServices final {
public:
  explicit SessionServices(kwx::EventLoop &eventLoop);

  // Stops lunadash-session.target when this started it.
  ~SessionServices();
  SessionServices(const SessionServices &) = delete;
  SessionServices &operator=(const SessionServices &) = delete;

  // systemctl --user import-environment, then
  // dbus-update-activation-environment --systemd, as Hyprland does.
  void publishActivationEnvironment(
      const ProcessEnvironment &environment,
      std::function<void(bool, const std::string &)> completion);
  // lunadash-session.target, bound to graphical-session.target, which
  // services such as the portals require. Skipped when systemd runs the
  // compositor (MANAGERPID) or with LUNADASH_NO_SD_TARGET=1.
  void startSessionTarget(const ProcessEnvironment &environment,
                          std::function<void()> completion);
  void refreshScreencastPortalServices(const ProcessEnvironment &environment,
                                       std::function<void()> completion = {});

private:
  void updateActivationEnvironment(
      const ProcessEnvironment &environment,
      const std::vector<std::string> &available,
      std::function<void(bool, const std::string &)> completion);
  bool startSystemctl(const ProcessEnvironment &environment,
                      const std::vector<std::string> &services,
                      std::function<void()> completion);

  ProcessRunner activationProcess_;
  ProcessRunner systemctlProcess_;
  bool sessionTarget_ = false;
};

} // namespace LunaDash
