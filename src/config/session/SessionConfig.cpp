#include "config/session/SessionConfig.hpp"

#include "config/file/ConfigFile.hpp"
#include "core/filesystem/FileIo.hpp"
#include "core/toml/Toml.hpp"

#include <cstdlib>
#include <optional>
#include <sstream>

namespace LunaDash {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;

constexpr std::size_t kMaxAutostart = 32;
constexpr std::size_t kMaxArguments = 64;

std::optional<std::vector<std::string>> command(const Json &value) {
  if (!value.is_array() || value.empty() || value.size() > kMaxArguments)
    return std::nullopt;
  std::vector<std::string> result;
  for (const auto &argument : value) {
    if (!argument.is_string())
      return std::nullopt;
    result.push_back(argument.get<std::string>());
  }
  if (result.front().empty())
    return std::nullopt;
  return result;
}

std::vector<fs::path> systemFiles() {
  std::vector<fs::path> paths;
  const char *dirs = std::getenv("XDG_CONFIG_DIRS");
  std::stringstream list(dirs && *dirs ? dirs : "/etc/xdg");
  for (std::string directory; std::getline(list, directory, ':');)
    if (!directory.empty() && fs::path(directory).is_absolute())
      paths.push_back(fs::path(directory) / "LunaDash/config.toml");
  return paths;
}
} // namespace

const char *sessionShellName(SessionConfig::Shell shell) {
  switch (shell) {
  case SessionConfig::Shell::Custom:
    return "custom";
  case SessionConfig::Shell::None:
    return "none";
  case SessionConfig::Shell::LunaDash:
    break;
  }
  return "lunadash";
}

Json SessionConfig::describe() const {
  return {{"shell", sessionShellName(shell)},
          {"shellCommand", shellCommand},
          {"launcherCommand", launcherCommand},
          {"autostart", autostart},
          {"inputMethodCommand", inputMethodCommand},
          {"source", source.string()},
          {"error", error}};
}

SessionConfig parseSessionConfig(const Json &document) {
  SessionConfig config;
  const auto reject = [](std::string message) {
    SessionConfig defaults;
    defaults.error = std::move(message);
    return defaults;
  };
  if (!document.is_object())
    return reject("[session] must be a table.");
  for (const auto &[key, value] : document.items()) {
    (void)value;
    if (key != "shell" && key != "shellCommand" && key != "launcherCommand" &&
        key != "autostart" && key != "inputMethodCommand")
      return reject("Unknown [session] key: " + key);
  }
  if (const auto shell = document.find("shell"); shell != document.end()) {
    if (*shell == "lunadash")
      config.shell = SessionConfig::Shell::LunaDash;
    else if (*shell == "custom")
      config.shell = SessionConfig::Shell::Custom;
    else if (*shell == "none")
      config.shell = SessionConfig::Shell::None;
    else
      return reject("\"shell\" must be \"lunadash\", \"custom\" or \"none\".");
  }
  if (const auto value = document.find("shellCommand"); value != document.end()) {
    const auto parsed = command(*value);
    if (!parsed)
      return reject("\"shellCommand\" must be a non-empty array of strings.");
    config.shellCommand = *parsed;
  }
  if (config.shell == SessionConfig::Shell::Custom && config.shellCommand.empty())
    return reject("A custom shell needs \"shellCommand\".");
  if (const auto value = document.find("launcherCommand"); value != document.end()) {
    const auto parsed = command(*value);
    if (!parsed)
      return reject("\"launcherCommand\" must be a non-empty array of strings.");
    config.launcherCommand = *parsed;
  }
  if (const auto value = document.find("autostart"); value != document.end()) {
    if (!value->is_array() || value->size() > kMaxAutostart)
      return reject("\"autostart\" must be an array of at most 32 commands.");
    for (const auto &entry : *value) {
      const auto parsed = command(entry);
      if (!parsed)
        return reject("Every \"autostart\" entry must be a non-empty array of strings.");
      config.autostart.push_back(*parsed);
    }
  }
  if (const auto value = document.find("inputMethodCommand");
      value != document.end()) {
    if (value->is_array() && value->empty()) {
      config.inputMethodCommand.clear();
    } else {
      const auto parsed = command(*value);
      if (!parsed)
        return reject("\"inputMethodCommand\" must be an array of strings; [] starts none.");
      config.inputMethodCommand = *parsed;
    }
  }
  return config;
}

SessionConfig loadSessionConfig() {
  SessionConfig config;
  const auto take = [&config](const Json &values, const fs::path &path) {
    const auto session = values.find("session");
    if (session == values.end())
      return false;
    config = parseSessionConfig(*session);
    config.source = path;
    return true;
  };
  const auto user = configFile().read();
  if (!user.error.empty()) {
    config.error = user.error;
    config.source = configFile().path();
  } else if (!take(*user.values, configFile().path())) {
    for (const auto &path : systemFiles())
      if (const auto text = readFile(path)) {
        std::string error;
        const auto values = parseToml(*text, &error);
        if (!values) {
          config.error = error;
          config.source = path;
          break;
        }
        if (take(*values, path))
          break;
      }
  }
  if (const char *shell = std::getenv("LUNADASH_SHELL"); shell && *shell) {
    if (std::string_view(shell) == "none")
      config.shell = SessionConfig::Shell::None;
    else if (std::string_view(shell) == "lunadash")
      config.shell = SessionConfig::Shell::LunaDash;
  }
  return config;
}

bool updateSessionConfig(const Json &changes, std::string *error) {
  if (!changes.is_object()) {
    *error = "Expected a JSON object.";
    return false;
  }
  auto session = readConfigTable("session");
  session.update(changes);
  if (const auto parsed = parseSessionConfig(session); !parsed.error.empty()) {
    *error = parsed.error;
    return false;
  }
  return writeConfigTable("session", std::move(session), error);
}

} // namespace LunaDash
