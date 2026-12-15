#include "compositor/wayland/WaylandCompositor.hpp"
#include "compositor/window/WindowTemplate.hpp"
#include "config/desktop/DesktopPreferenceStore.hpp"
#include "config/desktop/DesktopPreferences.hpp"
#include "config/desktop/PreferenceKeys.hpp"
#include "core/json/JsonAccess.hpp"
#include "core/log/Log.hpp"

#include <string>

namespace LunaDash {

std::string WaylandCompositor::selectedWindowTemplateKey() const {
  return windowTemplateForKey(
             preferenceValue(desktopPreferences(), Preference::windowStyle))
      .key;
}

Json WaylandCompositor::currentWindowLayoutSettings() const {
  if (!windowTemplate_)
    return Json::object();

  auto values = windowTemplate_->layoutSettingsDefaults;

  // Templates that share the desktop gap take the gap preference.
  if (windowTemplate_->sharesDesktopGap) {
    const auto preferences = desktopPreferences();
    if (preferences.contains(Preference::gap.name))
      values["gap"] = jsonInt(preferences, Preference::gap.name);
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
