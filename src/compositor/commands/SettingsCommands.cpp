#include "compositor/commands/CompositorCommands.hpp"
#include "compositor/input/KeyBindings.hpp"
#include "compositor/wallpaper/WallpaperPalette.hpp"
#include "compositor/wallpaper/WallpaperSettings.hpp"
#include "compositor/wayland/Register.hpp"
#include "compositor/wayland/WaylandCompositor.hpp"
#include "compositor/window/WindowTemplate.hpp"
#include "config/appearance/AppearancePalette.hpp"
#include "config/appearance/AppearancePresets.hpp"
#include "config/appearance/ThemeSync.hpp"
#include "config/desktop/DesktopPreferenceStore.hpp"
#include "config/desktop/DesktopPreferences.hpp"
#include "config/desktop/PreferenceKeys.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace LunaDash {
namespace {


void synchronizeThemeWithPreferences() {
  const auto preferences = desktopPreferences();
  synchronizeApplicationTheme(preferences, appearancePalette(preferences));
}

} // namespace

void CompositorCommands::registerSettingsCommands(CommandRegistry &registry) {
  using C = WaylandCompositor;
  using R = CommandRequest;

  // While the shortcut editor records a key, shortcuts are not executed.
  registry.add("shortcut-capture", [](C &c, const R &r) -> CommandResult {
    if (r.value != "true" && r.value != "false")
      return invalidCommand();
    c.shortcutCapture_ = r.value == "true";
    return {};
  });
  // {"mode": "normal", "keys": "Meta+T", "action": "spawn kitty"}, with
  // "replace": the keys the binding had before, when it moves.
  registry.add("bind", [](C &c, const R &r) -> CommandResult {
    const auto binding = nlohmann::json::parse(r.value, nullptr, false);
    if (!binding.is_object())
      return commandError("Expected {\"mode\", \"keys\", \"action\"}.");
    std::string error;
    if (!c.keyBindings_->bind(jsonString(binding, "mode", "normal"),
                              jsonString(binding, "keys"),
                              jsonString(binding, "action"),
                              jsonString(binding, "replace"), &error))
      return commandError(error);
    return {};
  });
  // {"mode": "normal", "keys": "Meta+T"}
  registry.add("unbind", [](C &c, const R &r) -> CommandResult {
    const auto binding = nlohmann::json::parse(r.value, nullptr, false);
    std::string error;
    if (!binding.is_object() ||
        !c.keyBindings_->unbind(jsonString(binding, "mode", "normal"),
                                jsonString(binding, "keys"), &error))
      return commandError(error.empty() ? "Expected {\"mode\", \"keys\"}." : error);
    return {};
  });
  registry.add("reset-keybindings", [](C &c, const R &) -> CommandResult {
    std::string error;
    if (!c.keyBindings_->reset(&error))
      return commandError(error);
    return {};
  });
  // An action with its arguments, as a key would run it: "focus-workspace 2".
  registry.add("action", [](C &c, const R &r) -> CommandResult {
    std::string error;
    if (!c.runAction(r.value, &error))
      return commandError(error);
    return {};
  });
  registry.add("open-settings", [](C &c, const R &r) -> CommandResult {
    c.openSettingsPage(r.value);
    return {};
  });
  registry.add("reset-preferences", [](C &c, const R &) -> CommandResult {
    ensureLegacyDesktopSettingsImported();
    std::string error;
    if (!resetDesktopPreferences(&error))
      return commandError(error);
    if (c.d) {
      c.d->loadOutputSizePreferences();
      c.d->updateNightLight();
    }
    c.applyInputConfiguration();
    c.arrange();
    return {};
  });
  registry.add("appearance", [](C &c, const R &r) -> CommandResult {
    const auto changes = parseJsonObject(r.value);
    if (!changes.is_object())
      return commandError("Expected a JSON object of desktop preferences.");
    std::string error;
    if (!updateDesktopPreferences(changes, &error))
      return commandError(error);
    // Publish color-scheme immediately so portal-aware Chromium/Electron/Qt
    // clients and gsettings-aware GTK applications follow the desktop switch
    // without waiting for the next shell status poll.
    synchronizeThemeWithPreferences();
    c.applyInputConfiguration();
    if (jsonBool(changes, "wallpaperColors")) {
      const auto path = wallpaperImagePath();
      refreshWallpaperPalette(c.d->eventLoop(), path, wallpaperIsVideo(path));
    }
    if (c.d) {
      c.d->loadOutputSizePreferences();
      c.d->updateNightLight();
    }
    c.arrange();
    return {};
  });
  const auto preset = [](bool (*apply)(std::string_view, std::string *),
                         bool synchronizeTheme) {
    return [apply, synchronizeTheme](C &c, const R &r) -> CommandResult {
      ensureLegacyDesktopSettingsImported();
      std::string error;
      if (!apply(r.value, &error))
        return commandError(error);
      if (synchronizeTheme)
        synchronizeThemeWithPreferences();
      if (c.d)
        c.d->updateNightLight();
      c.arrange();
      return {};
    };
  };
  registry.add("appearance-preset-save", preset(saveAppearancePreset, false));
  registry.add("appearance-preset-apply", preset(applyAppearancePreset, true));
  registry.add("appearance-preset-delete", preset(deleteAppearancePreset, false));
  registry.add("eye-care", [](C &c, const R &r) -> CommandResult {
    if (r.value != "toggle" && r.value != "true" && r.value != "false")
      return commandError("Eye care expects toggle, true or false.");
    const bool enabled =
        r.value == "toggle"
            ? !preferenceValue(desktopPreferences(), Preference::eyeCare)
            : r.value == "true";
    std::string error;
    if (!updateDesktopPreferences({{Preference::eyeCare.name, enabled}}, &error))
      return commandError(error);
    if (c.d)
      c.d->updateNightLight();
    c.arrange();
    return {};
  });
  registry.add("finish-setup", [](C &, const R &) -> CommandResult {
    std::string error;
    if (!setSetupComplete(true, &error))
      return commandError(error);
    return {};
  });
  registry.add("setup", [](C &c, const R &) -> CommandResult {
    std::string error;
    if (!setSetupComplete(false, &error))
      return commandError(error);
    // The shell's Welcome finishes setup again when it is closed.
    c.sendShellRequest("welcome");
    return {};
  });
}

} // namespace LunaDash
