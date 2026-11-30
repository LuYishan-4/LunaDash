#include "config/file/FormerFiles.hpp"

#include <fstream>
#include <system_error>

namespace LunaDash {
namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;

constexpr auto preferences = "LunaDash/desktop-preferences.json";
constexpr auto session = "LunaDash/session.json";
constexpr auto applications = "LunaDash/default-applications.json";
constexpr auto extensions = "LuDash/extensions.json";
constexpr auto launch = "lunadash/launch-capabilities.json";
constexpr auto presets = "lunadash/presets";

// Empty when the file is missing or not a JSON object.
Json readObject(const fs::path &path) {
  std::ifstream input(path, std::ios::binary);
  auto parsed = input ? Json::parse(input, nullptr, false) : Json();
  return parsed.is_object() ? parsed : Json::object();
}

} // namespace

bool hasFormerFiles(const fs::path &root) {
  std::error_code error;
  for (const auto *name :
       {preferences, session, applications, extensions, launch, presets})
    if (fs::exists(root / name, error))
      return true;
  return false;
}

void splitDesktopSettings(const Json &settings, Json *config, Json *state) {
  for (const auto *name : {"preferences", "keybindings", "displays",
                           "windowLayouts", "wallpaper"}) {
    const auto table = settings.find(name);
    if (table != settings.end() && table->is_object())
      (*config)[name] = *table;
    else
      config->erase(name);
  }
  for (const auto *name : {"setupComplete", "desktopPreferencesImported",
                           "legacyLanguagePreferenceIgnored", "shortcuts"}) {
    const auto value = settings.find(name);
    if (value != settings.end())
      (*state)[name] = *value;
    else
      state->erase(name);
  }
  state->erase("wallpaper");
  if (!config->contains("wallpaper"))
    return;
  for (const auto *name : {"history", "libraryRefresh", "revision"}) {
    auto &wallpaper = (*config)["wallpaper"];
    if (!wallpaper.contains(name))
      continue;
    (*state)["wallpaper"][name] = wallpaper[name];
    wallpaper.erase(name);
  }
}

FormerSettings readFormerFiles(const fs::path &root) {
  FormerSettings former;
  if (const auto stored = readObject(root / preferences);
      stored.value("schema", Json()) == 1)
    splitDesktopSettings(stored, &former.config, &former.state);
  former.config["session"] = readObject(root / session);
  former.config["applications"] = readObject(root / applications);
  if (auto stored = readObject(root / extensions);
      stored.value("schemaVersion", Json()) == 1) {
    stored.erase("schemaVersion");
    former.config["extensions"] = std::move(stored);
  }
  if (const auto stored = readObject(root / launch);
      stored.value("schemaVersion", Json()) == 1 &&
      stored.contains("applications"))
    former.config["launch"]["applications"] = stored["applications"];
  std::error_code error;
  for (fs::directory_iterator entry(root / presets, error), end;
       !error && entry != end; entry.increment(error))
    if (entry->path().extension() == ".json")
      if (const auto preset = readObject(entry->path());
          preset.contains("appearance"))
        former.config["presets"][entry->path().stem().string()] =
            preset["appearance"];
  // Marks the files as taken over even when they held nothing.
  former.state["formerFilesImported"] = true;
  return former;
}

} // namespace LunaDash
