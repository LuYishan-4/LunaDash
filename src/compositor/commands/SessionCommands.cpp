#include "compositor/commands/CompositorCommands.hpp"
#include "compositor/server/InputPreferences.hpp"
#include "compositor/session/SessionActions.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/wayland/WaylandCompositor.hpp"
#include "core/log/Log.hpp"

namespace LunaDash {

void CompositorCommands::registerSessionCommands(CommandRegistry &registry) {
  using C = WaylandCompositor;
  using R = CommandRequest;

  registry.add("debug", [](C &c, const R &) -> CommandResult {
    return c.debugSnapshot();
  });
  registry.add("session-action", [](C &c, const R &r) -> CommandResult {
    std::string error;
    if (!isValidSessionAction(r.value) || !c.sessionActions_->execute(r.value, &error))
      return commandError(error.empty() ? "Invalid session action." : error);
    return {};
  });
  registry.add("quit", [](C &c, const R &r) -> CommandResult {
    if (r.value != "confirm")
      return commandError("Logout requires explicit confirmation.");
    logInfo("LunaDash logout requested through the control channel.");
    c.d->scheduleCallback(0, [&c] { c.requestShutdown(); });
    return {};
  });
  // Editing shortcuts (copy, paste, cut, selectAll) for the focused application.
  registry.add("send-key", [](C &c, const R &r) -> CommandResult {
    std::string error = "The seat is not ready.";
    if (!c.d || !c.d->input ||
        !sendEditingKeyChord(c.d->input->seat(), r.value, &error))
      return commandError(error);
    return {};
  });
}

} // namespace LunaDash
