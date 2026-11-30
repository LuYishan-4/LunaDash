#include "compositor/commands/CompositorCommands.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/wayland/WaylandCompositor.hpp"

#include <string>

namespace LunaDash {

void CompositorCommands::registerDisplayCommands(CommandRegistry &registry) {
  using C = WaylandCompositor;
  using R = CommandRequest;

  registry.add("display-configure", [](C &c, const R &r) -> CommandResult {
    const auto changes = parseJsonObject(r.value);
    std::string error;
    if (!changes.is_object() || !c.d->configureDisplay(changes, &error))
      return commandError(error.empty() ? "Invalid display configuration." : error);
    return {};
  });
  registry.add("display-confirm", [](C &c, const R &) -> CommandResult {
    c.d->confirmDisplay();
    return {};
  });
  registry.add("display-revert", [](C &c, const R &) -> CommandResult {
    c.d->revertDisplay();
    return {};
  });
  // The nested (virtual output) desktop size, e.g. 1440x900.
  registry.add("desktop-size", [](C &c, const R &r) -> CommandResult {
    std::string error;
    if (!c.d || !c.d->resizePrimaryOutput(r.value, &error))
      return commandError(error);
    return {};
  });
}

} // namespace LunaDash
