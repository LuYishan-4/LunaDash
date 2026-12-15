#pragma once

#include "core/geometry/Geometry.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace LunaDash {

nlohmann::json defaultDesktopPreferenceValues();

std::optional<Size> parseVirtualOutputSize(std::string_view text);
// The size of an output that advertises no modes (nested windows, headless
// outputs) until something resizes it.
Size virtualOutputSize(const nlohmann::json &preferences);
// The sizes desktop-size and the nested Settings → Display modes offer.
std::vector<Size> virtualOutputSizes(const nlohmann::json &preferences);
nlohmann::json loadDesktopPreferences();
// Changes whenever config.toml or state.toml does (written by any process),
// so results derived from them can be cached.
std::uint64_t desktopPreferenceStoreGeneration();
bool saveDesktopPreferences(const nlohmann::json &changes, std::string *error);
bool resetDesktopPreferences(std::string *error);
nlohmann::json loadWallpaperSettings();
bool saveWallpaperSettings(const nlohmann::json &changes, std::string *error);
// Key bindings by mode: {"normal": {"Meta+Q": "close-window", …}, "overview": {…}};
// an empty object when none are stored.
nlohmann::json loadKeyBindings();
bool saveKeyBindings(const nlohmann::json &bindings, std::string *error);
// Forgets the stored bindings: the defaults apply again.
bool clearKeyBindings(std::string *error);
nlohmann::json loadWindowLayoutSettings(std::string_view templateKey);
bool saveWindowLayoutSettings(std::string_view templateKey,
                              const nlohmann::json &settings,
                              std::string *error);
nlohmann::json loadDisplaySettings(std::string_view output);
bool saveDisplaySettings(std::string_view output,
                         const nlohmann::json &settings, std::string *error);
bool isDesktopSetupComplete();
bool setDesktopSetupComplete(bool complete, std::string *error);

} // namespace LunaDash
