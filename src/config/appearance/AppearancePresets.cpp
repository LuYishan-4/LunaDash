#include "config/appearance/AppearancePresets.hpp"

#include "config/desktop/DesktopPreferenceStore.hpp"
#include "config/file/ConfigFile.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <string_view>
#include <utility>

namespace LunaDash {
namespace {
using Json = nlohmann::json;

constexpr std::size_t kPresetLimit = 64;
constexpr std::array<std::string_view, 16> kAppearanceKeys = {
    "accent",
    "secondaryAccent",
    "themeMode",
    "wallpaperColors",
    "gap",
    "panelHeight",
    "blur",
    "blurRadius",
    "windowOpacity",
    "animations",
    "animationDuration",
    "fontFamily",
    "eyeCare",
    "eyeCareTemperature",
    "dockEnabled",
    "dockAutoHide"};

void setError(std::string *error, std::string message) {
  if (error)
    *error = std::move(message);
}

bool validName(std::string_view name) {
  if (name.empty() || name.size() > 48 ||
      !std::isalnum(static_cast<unsigned char>(name.front())))
    return false;
  return std::all_of(name.begin(), name.end(), [](unsigned char character) {
    return std::isalnum(character) || character == '_' || character == '-';
  });
}

constexpr auto kInvalidName =
    "Preset names use 1–48 letters, digits, underscores or hyphens.";

} // namespace

Json appearancePresets() {
  Json result = Json::array();
  const auto presets = readConfigTable("presets");
  for (const auto &[name, values] : presets.items())
    if (validName(name) && values.is_object() && result.size() < kPresetLimit)
      result.push_back({{"name", name}});
  return result;
}

bool saveAppearancePreset(std::string_view name, std::string *error) {
  if (error)
    error->clear();
  if (!validName(name)) {
    setError(error, kInvalidName);
    return false;
  }
  auto presets = readConfigTable("presets");
  if (presets.size() >= kPresetLimit && !presets.contains(name)) {
    setError(error, "Keep at most 64 appearance presets.");
    return false;
  }
  const auto preferences = loadDesktopPreferences();
  Json values = Json::object();
  for (const auto key : kAppearanceKeys) {
    const auto found = preferences.find(key);
    if (found != preferences.end())
      values[std::string(key)] = *found;
  }
  presets[std::string(name)] = std::move(values);
  return writeConfigTable("presets", std::move(presets), error);
}

bool applyAppearancePreset(std::string_view name, std::string *error) {
  if (error)
    error->clear();
  const auto presets = readConfigTable("presets");
  const auto values = presets.find(name);
  if (!validName(name) || values == presets.end() || !values->is_object()) {
    setError(error, "Appearance preset was not found.");
    return false;
  }
  for (const auto &[key, value] : values->items())
    if (std::ranges::find(kAppearanceKeys, key) == kAppearanceKeys.end()) {
      setError(error, "Unknown preset setting: " + key);
      return false;
    }
  return saveDesktopPreferences(*values, error);
}

bool deleteAppearancePreset(std::string_view name, std::string *error) {
  if (error)
    error->clear();
  auto presets = readConfigTable("presets");
  if (!presets.contains(name)) {
    setError(error, "Appearance preset was not found.");
    return false;
  }
  presets.erase(std::string(name));
  return writeConfigTable("presets", std::move(presets), error);
}

} // namespace LunaDash
