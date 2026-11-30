#pragma once

#include <nlohmann/json.hpp>

#include <filesystem>

namespace LunaDash {

// The JSON files settings were kept in before config.toml, under `root`
// (XDG_CONFIG_HOME).
struct FormerSettings {
  nlohmann::json config = nlohmann::json::object();
  nlohmann::json state = nlohmann::json::object();
};

bool hasFormerFiles(const std::filesystem::path &root);
FormerSettings readFormerFiles(const std::filesystem::path &root);
// Splits the desktop settings into what config.toml and state.toml hold.
void splitDesktopSettings(const nlohmann::json &settings, nlohmann::json *config,
                          nlohmann::json *state);

} // namespace LunaDash
