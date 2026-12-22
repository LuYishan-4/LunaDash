#include "config/desktop/DesktopPreferences.hpp"

#include "config/desktop/DesktopPreferenceStore.hpp"

#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>

namespace LunaDash {
using Json = nlohmann::json;

Json desktopPreferences() {
  // Validating and merging the store is redone only when the file changed.
  static std::mutex mutex;
  static std::uint64_t cachedGeneration = 0;
  static Json cached;
  const auto generation = desktopPreferenceStoreGeneration();
  std::lock_guard lock(mutex);
  if (generation != 0 && generation == cachedGeneration)
    return cached;
  auto result = loadDesktopPreferences();
  const auto wallpaper = loadWallpaperSettings();
  result["wallpaperHistory"] =
      wallpaper.value("history", Json::array());
  result["wallpaperRevision"] =
      wallpaper.value("revision", std::uint64_t{0});
  // Built from a store at least as new as `generation`; a newer one only
  // makes the next call rebuild.
  cached = result;
  cachedGeneration = generation;
  return result;
}

bool updateDesktopPreferences(const Json &changes, std::string *error) {
  return saveDesktopPreferences(changes, error);
}

bool setupComplete() {
  return isDesktopSetupComplete();
}

bool setSetupComplete(bool complete, std::string *error) {
  return setDesktopSetupComplete(complete, error);
}

} // namespace LunaDash
