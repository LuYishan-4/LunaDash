#pragma once
#include <nlohmann/json.hpp>

#include <string>
#include <string_view>

namespace LunaDash {
nlohmann::json desktopPreferences();
bool updateDesktopPreferences(const nlohmann::json &changes,
                              std::string *error);
bool setupComplete();
bool setSetupComplete(bool complete, std::string *error);
} // namespace LunaDash
