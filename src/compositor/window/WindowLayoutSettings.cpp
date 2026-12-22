#include "compositor/wayland/WaylandCompositor.hpp"
#include "compositor/window/WindowTemplate.hpp"
#include "config/desktop/DesktopPreferenceStore.hpp"
#include "config/desktop/DesktopPreferences.hpp"
#include "config/desktop/PreferenceKeys.hpp"
#include "core/json/JsonAccess.hpp"
#include "core/log/Log.hpp"

#include <string>

namespace LunaDash {

Json WaylandCompositor::currentWindowLayoutSettings() const {
  if (!windowTemplate_)
    return Json::object();

  auto values = windowTemplate_->layoutSettingsDefaults;

  // Templates that share the desktop gaps take the gap preferences.
  if (windowTemplate_->sharesDesktopGap) {
    const auto preferences = desktopPreferences();
    for (const auto *key : {Preference::gap.name, Preference::outerGap.name})
      if (preferences.contains(key))
        values[key] = jsonInt(preferences, key);
  }

  // Settings a former layout of this template stored are left out.
  const auto storedValues = jsonAsObject(loadWindowLayoutSettings(windowTemplate_->key));
  for (auto it = storedValues.begin(); it != storedValues.end(); ++it)
    if (windowTemplate_->layoutSettingsSchema.contains(it.key()))
      values[it.key()] = it.value();

  if (!validateWindowLayoutSettings(*windowTemplate_, values, nullptr))
    return windowTemplate_->layoutSettingsDefaults;
  return values;
}

bool WaylandCompositor::updateWindowLayoutSettings(const Json &changes,
                                                   std::string *error) {
  if (!windowTemplate_) {
    if (error)
      *error = "No window layout template is active.";
    return false;
  }
  if (!validateWindowLayoutSettings(*windowTemplate_, changes, error))
    return false;

  auto values = currentWindowLayoutSettings();
  for (auto it = changes.begin(); it != changes.end(); ++it)
    values[it.key()] = it.value();
  if (!validateWindowLayoutSettings(*windowTemplate_, values, error))
    return false;

  std::string storageError;
  if (!saveWindowLayoutSettings(windowTemplate_->key, values, &storageError)) {
    if (error)
      *error = storageError;
    return false;
  }
  return true;
}

bool WaylandCompositor::performLayoutAction(const std::string &action,
                                            const Json &payload) {
  return windowTemplate_ &&
         performWindowLayoutAction(*windowLayout_, *windowTemplate_, action,
                                   payload);
}

} // namespace LunaDash
