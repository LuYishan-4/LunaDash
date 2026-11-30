#pragma once

#include <nlohmann/json.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace LunaDash {

// What a LunaDash session starts besides the compositor, from config.toml:
//
//   [session]
//   shell = "lunadash"                # or "custom" or "none"
//   shellCommand = ["waybar"]         # required for "custom"
//   launcherCommand = ["fuzzel"]      # Super / launcher shortcut without the
//                                     # LunaDash shell
//   autostart = [["mako"], ["swaybg", "-c", "#202020"]]
//   inputMethodCommand = ["fcitx5", "--replace"]  # [] starts none
//
// The user's table wins over that of the first
// $XDG_CONFIG_DIRS/LunaDash/config.toml with one (the installer's system
// default). LUNADASH_SHELL (lunadash, none) overrides the shell for one session.
struct SessionConfig {
  enum class Shell { LunaDash, Custom, None };

  Shell shell = Shell::LunaDash;
  std::vector<std::string> shellCommand;
  std::vector<std::string> launcherCommand;
  std::vector<std::vector<std::string>> autostart;
  // The input method the session starts before its shell; empty starts none.
  std::vector<std::string> inputMethodCommand{"fcitx5", "--replace"};
  // The file that was read, empty when none exists.
  std::filesystem::path source;
  // Why the file was rejected; the defaults are used then.
  std::string error;

  nlohmann::json describe() const;
};

const char *sessionShellName(SessionConfig::Shell shell);

// Validates the [session] table; on failure `error` says why and the defaults are kept.
SessionConfig parseSessionConfig(const nlohmann::json &document);

SessionConfig loadSessionConfig();
// Changes these keys of the user's [session] table, if the result is valid.
bool updateSessionConfig(const nlohmann::json &changes, std::string *error);

} // namespace LunaDash
