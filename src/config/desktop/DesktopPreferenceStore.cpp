#include "config/desktop/DesktopPreferenceStore.hpp"
#include "config/desktop/PreferenceKeys.hpp"
#include "config/file/ConfigFile.hpp"
#include "config/file/FormerFiles.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string_view>
#include <system_error>
#include <vector>

namespace LunaDash {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;

fs::path configRoot() {
  if (const char *xdg = std::getenv("XDG_CONFIG_HOME");
      xdg && *xdg && fs::path(xdg).is_absolute())
    return xdg;
  if (const char *home = std::getenv("HOME"); home && *home)
    return fs::path(home) / ".config";
  return {};
}

fs::path picturesDirectory() {
  const char *homeValue = std::getenv("HOME");
  if (!homeValue || !*homeValue)
    return {};
  const fs::path home(homeValue);
  std::ifstream input(configRoot() / "user-dirs.dirs");
  std::string line;
  while (std::getline(input, line)) {
    constexpr std::string_view key = "XDG_PICTURES_DIR=";
    if (!std::string_view(line).starts_with(key))
      continue;
    auto value = std::string_view(line).substr(key.size());
    if (value.size() < 2 || value.front() != '"' || value.back() != '"')
      break;
    value.remove_prefix(1);
    value.remove_suffix(1);
    std::string expanded;
    for (std::size_t index = 0; index < value.size(); ++index) {
      if (value[index] == '\\' && index + 1 < value.size()) {
        expanded.push_back(value[++index]);
      } else if (value.substr(index).starts_with("$HOME")) {
        expanded += home.string();
        index += 4;
      } else if (value.substr(index).starts_with("${HOME}")) {
        expanded += home.string();
        index += 6;
      } else {
        expanded.push_back(value[index]);
      }
    }
    if (fs::path(expanded).is_absolute())
      return expanded;
    break;
  }
  return home / "Pictures";
}

void setError(std::string *error, std::string message) {
  if (error)
    *error = std::move(message);
}

Json emptyStore() {
  return {{"preferences", Json::object()},
          {"setupComplete", false},
          {"desktopPreferencesImported", false},
          {"legacyLanguagePreferenceIgnored", false},
          {"windowLayouts", Json::object()},
          {"displays", Json::object()}};
}

// The desktop's part of config.toml and state.toml as one document.
Json combinedStore(const Json &config, const Json &state) {
  auto result = emptyStore();
  for (const auto *name : {"preferences", "keybindings", "displays",
                           "windowLayouts", "wallpaper"})
    if (const auto table = config.find(name);
        table != config.end() && table->is_object())
      result[name] = *table;
  for (const auto *name : {"setupComplete", "desktopPreferencesImported",
                           "legacyLanguagePreferenceIgnored"})
    if (const auto flag = state.find(name);
        flag != state.end() && flag->is_boolean())
      result[name] = *flag;
  // The former bindings, until KeyBindings migrates them.
  if (const auto shortcuts = state.find("shortcuts");
      shortcuts != state.end() && shortcuts->is_object())
    result["shortcuts"] = *shortcuts;
  if (const auto wallpaper = state.find("wallpaper");
      wallpaper != state.end() && wallpaper->is_object())
    result["wallpaper"].update(*wallpaper);
  return result;
}

// The combined store, reused while neither file changes: the compositor reads
// preferences many times per layout pass.
struct StoreCache {
  std::mutex mutex;
  std::uint64_t config = 0;
  std::uint64_t state = 0;
  Json store = emptyStore();
};

Json readStore() {
  const auto config = configFile().read();
  const auto state = stateFile().read();
  static StoreCache cache;
  std::lock_guard lock(cache.mutex);
  if (cache.config != config.generation || cache.state != state.generation) {
    cache.store = combinedStore(*config.values, *state.values);
    cache.config = config.generation;
    cache.state = state.generation;
  }
  return cache.store;
}

// Needs a ConfigLock.
bool writeStore(const Json &store, std::string *error) {
  auto config = *configFile().read().values;
  auto state = *stateFile().read().values;
  splitDesktopSettings(store, &config, &state);
  return configFile().write(config, error) && stateFile().write(state, error);
}

bool isString(const Json &value, std::size_t maximumBytes) {
  if (!value.is_string())
    return false;
  const auto &text = value.get_ref<const std::string &>();
  return text.size() <= maximumBytes && text.find('\0') == std::string::npos;
}

bool withinUtf16Length(std::string_view text, std::size_t maximum) {
  std::size_t units = 0;
  for (std::size_t index = 0; index < text.size();) {
    const auto lead = static_cast<unsigned char>(text[index]);
    std::size_t length = lead < 0x80             ? 1
                         : (lead & 0xe0) == 0xc0 ? 2
                         : (lead & 0xf0) == 0xe0 ? 3
                         : (lead & 0xf8) == 0xf0 ? 4
                                                 : 0;
    if (length == 0 || index + length > text.size())
      return false;
    for (std::size_t offset = 1; offset < length; ++offset)
      if ((static_cast<unsigned char>(text[index + offset]) & 0xc0) != 0x80)
        return false;
    const std::size_t added = length == 4 ? 2 : 1;
    if (added > maximum - std::min(units, maximum))
      return false;
    units += added;
    index += length;
  }
  return units <= maximum;
}

bool validPort(std::string_view text) {
  if (text.empty())
    return false;
  unsigned int port = 0;
  const auto [parsed, error] =
      std::from_chars(text.data(), text.data() + text.size(), port);
  return error == std::errc{} && parsed == text.data() + text.size() &&
         port <= 65535;
}

bool validHostPort(std::string_view hostPort) {
  if (hostPort.empty())
    return false;
  if (hostPort.front() == '[') {
    const auto close = hostPort.find(']');
    if (close == std::string_view::npos || close <= 1)
      return false;
    const auto suffix = hostPort.substr(close + 1);
    return suffix.empty() ||
           (suffix.front() == ':' && validPort(suffix.substr(1)));
  }
  const auto firstColon = hostPort.find(':');
  if (firstColon == std::string_view::npos)
    return true;
  if (hostPort.find(':', firstColon + 1) != std::string_view::npos ||
      firstColon == 0)
    return false;
  return validPort(hostPort.substr(firstColon + 1));
}

bool validColor(const Json &value) {
  if (!isString(value, 7))
    return false;
  const auto &color = value.get_ref<const std::string &>();
  if (color.size() != 7 || color.front() != '#')
    return false;
  return std::all_of(color.begin() + 1, color.end(), [](unsigned char ch) {
    return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') ||
           (ch >= 'A' && ch <= 'F');
  });
}

bool validProxyText(const Json &value, bool url) {
  if (!isString(value, 512))
    return false;
  const auto &text = value.get_ref<const std::string &>();
  if (text.find_first_of("\r\n\t ") != std::string::npos)
    return false;
  if (!url || text.empty())
    return true;
  const auto separator = text.find("://");
  if (separator == std::string::npos)
    return false;
  auto scheme = text.substr(0, separator);
  std::transform(
      scheme.begin(), scheme.end(), scheme.begin(),
      [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  if (scheme != "http" && scheme != "https" && scheme != "socks" &&
      scheme != "socks5")
    return false;
  const auto authorityStart = separator + 3;
  const auto authorityEnd = text.find_first_of("/?#", authorityStart);
  const auto authority =
      text.substr(authorityStart, authorityEnd == std::string::npos
                                      ? std::string::npos
                                      : authorityEnd - authorityStart);
  if (authority.empty())
    return false;
  const auto at = authority.rfind('@');
  const auto hostPort = authority.substr(at == std::string::npos ? 0 : at + 1);
  return hostPort.find_first_of("<>\"'") == std::string::npos &&
         validHostPort(hostPort);
}

bool integerWithin(const Json &value, std::int64_t minimum,
                   std::int64_t maximum) {
  if (!value.is_number_integer())
    return false;
  if (value.is_number_unsigned()) {
    const auto number = value.get<std::uint64_t>();
    return maximum >= 0 &&
           number >= static_cast<std::uint64_t>(std::max<std::int64_t>(0, minimum)) &&
           number <= static_cast<std::uint64_t>(maximum);
  }
  const auto number = value.get<std::int64_t>();
  return number >= minimum && number <= maximum;
}

bool validDesktopPreference(std::string_view key, const Json &value) {
  if (key == "themeMode")
    return value.is_string() &&
           (value == "dark" || value == "light" || value == "auto");
  if (key == "wallpaperDirectory")
    return isString(value, 4096) &&
           fs::path(value.get<std::string>()).is_absolute() &&
           value.get_ref<const std::string &>().find('\n') == std::string::npos;
  if (key == Preference::allowTearing.name ||
      key == Preference::directScanout.name || key == Preference::hdr.name)
    return value.is_boolean();
  if (key == Preference::adaptiveSync.name)
    return value.is_string() &&
           (value == "off" || value == "fullscreen" || value == "always");
  if (key == Preference::hdrSdrBrightness.name)
    return integerWithin(value, 80, 500);
  if (key == "wallpaperColors" || key == "eyeCare" ||
      key == "syncApplicationThemes" || key == "dockEnabled" ||
      key == "dockAutoHide" || key == Preference::mouseMotion.acceleration ||
      key == Preference::mouseMotion.naturalScroll ||
      key == Preference::touchpadMotion.acceleration ||
      key == Preference::touchpadMotion.naturalScroll ||
      key == Preference::touchpadTap ||
      key == Preference::touchpadDisableWhileTyping)
    return value.is_boolean();
  if (key == Preference::mouseMotion.speed ||
      key == Preference::touchpadMotion.speed)
    return integerWithin(value, -100, 100);
  if (key == Preference::mouseScrollSpeed.name ||
      key == Preference::touchpadScrollSpeed.name)
    return integerWithin(value, 20, 300);
  if (key == "keyboardLayout")
    return value.is_string() &&
           (value == "us" || value == "gb" || value == "de" || value == "fr" ||
            value == "es" || value == "jp" || value == "tw");
  if (key == "windowStyle")
    return value.is_string() && (value == "tiling" || value == "stacking");
  if (key == "fontFamily")
    return value.is_string() &&
           (value == "sans-serif" || value == "serif" || value == "monospace");
  if (key == "proxyHttp" || key == "proxyHttps" || key == "proxySocks")
    return validProxyText(value, true);
  if (key == "proxyBypass")
    return validProxyText(value, false);
  if (key == "colorPins") {
    if (!value.is_array() || value.size() > 16)
      return false;
    std::vector<std::string> seen;
    for (const auto &color : value) {
      if (!validColor(color))
        return false;
      auto normalized = color.get<std::string>();
      std::transform(
          normalized.begin(), normalized.end(), normalized.begin(),
          [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
      if (std::find(seen.begin(), seen.end(), normalized) != seen.end())
        return false;
      seen.push_back(std::move(normalized));
    }
    return true;
  }
  if (key == "workspaceCount" || key == "eyeCareTemperature" ||
      key == "cursorSize") {
    if (!value.is_number())
      return false;
    const double number = value.get<double>();
    const double minimum = key == "workspaceCount"       ? 1
                           : key == "eyeCareTemperature" ? 2500
                                                         : 16;
    const double maximum = key == "workspaceCount"       ? 10
                           : key == "eyeCareTemperature" ? 6500
                                                         : 64;
    return std::isfinite(number) && std::floor(number) == number &&
           number >= minimum && number <= maximum;
  }
  if (key == "virtualOutputSize")
    return isString(value, 16) &&
           parseVirtualOutputSize(value.get<std::string>()).has_value();
  if (key == "virtualOutputSizes") {
    if (!value.is_array() || value.empty() || value.size() > 8)
      return false;
    std::vector<Size> seen;
    for (const auto &entry : value) {
      const auto size = isString(entry, 16)
                            ? parseVirtualOutputSize(entry.get<std::string>())
                            : std::nullopt;
      if (!size || std::find(seen.begin(), seen.end(), *size) != seen.end())
        return false;
      seen.push_back(*size);
    }
    return true;
  }
  if (key == "accent" || key == "secondaryAccent")
    return validColor(value);
  if (key == "overview" || key == "showHostDetails" || key == "blur" ||
      key == "animations" || key == "clock24Hour" || key == "proxyEnabled")
    return value.is_boolean();
  if (key == "gap" || key == "panelHeight" || key == "blurRadius" ||
      key == "windowOpacity" || key == "animationDuration") {
    if (!value.is_number())
      return false;
    const double number = value.get<double>();
    const double minimum = key == "gap"             ? 4
                           : key == "panelHeight"   ? 32
                           : key == "windowOpacity" ? 60
                                                    : 0;
    const double maximum = key == "gap" || key == "blurRadius" ? 32
                           : key == "panelHeight"              ? 56
                           : key == "windowOpacity"            ? 100
                                                               : 600;
    return std::isfinite(number) && std::floor(number) == number &&
           number >= minimum && number <= maximum;
  }
  return false;
}

Json defaultWallpaperSettings() {
  return {{"mode", "image"},
          {"image", ""},
          {"shader", 0},
          {"history", Json::array()},
          {"favorites", Json::array()},
          {"revision", std::uint64_t{0}},
          {"libraryRefresh", ""}};
}

Json desktopPreferencesFromStore(const Json &store) {
  auto result = defaultDesktopPreferenceValues();
  const auto preferences = store.find("preferences");
  if (preferences == store.end() || !preferences->is_object())
    return result;
  for (auto it = preferences->begin(); it != preferences->end(); ++it)
    if (validDesktopPreference(it.key(), it.value()))
      result[it.key()] = it.value();
  return result;
}

bool validWallpaperSetting(std::string_view key, const Json &value) {
  if (key == "mode")
    return value == "image" || value == "shader";
  if (key == "image")
    return isString(value, 4096) &&
           (value.get_ref<const std::string &>().empty() ||
            fs::path(value.get<std::string>()).is_absolute());
  if (key == "shader")
    return value.is_number() &&
           (value.get<double>() == 0 || value.get<double>() == 1);
  if (key == "history" || key == "favorites") {
    const std::size_t maximum = key == "history" ? 12 : 256;
    if (!value.is_array() || value.size() > maximum)
      return false;
    std::vector<std::string> seen;
    for (const auto &entry : value) {
      if (!isString(entry, 4096) ||
          !fs::path(entry.get<std::string>()).is_absolute())
        return false;
      const auto path = entry.get<std::string>();
      if (std::find(seen.begin(), seen.end(), path) != seen.end())
        return false;
      seen.push_back(path);
    }
    return true;
  }
  if (key == "revision")
    return value.is_number_unsigned() ||
           (value.is_number_integer() && value.get<std::int64_t>() >= 0);
  if (key == "libraryRefresh")
    return isString(value, 64);
  return false;
}

Json wallpaperSettingsFromStore(const Json &store) {
  auto result = defaultWallpaperSettings();
  const auto saved = store.find("wallpaper");
  if (saved == store.end() || !saved->is_object())
    return result;
  for (auto it = saved->begin(); it != saved->end(); ++it)
    if (validWallpaperSetting(it.key(), it.value()))
      result[it.key()] = it.value();
  return result;
}

} // namespace

std::uint64_t desktopPreferenceStoreGeneration() {
  // Each only grows, so together they change with either file.
  return configFile().read().generation + stateFile().read().generation;
}

Json defaultDesktopPreferenceValues() {
  return {
      {"accent", "#9ccbfb"},
      {"secondaryAccent", "#41576b"},
      {"themeMode", "dark"},
      {"wallpaperColors", true},
      {"wallpaperDirectory", (picturesDirectory() / "Wallpapers").string()},
      {Preference::eyeCare.name, Preference::eyeCare.fallback},
      {Preference::eyeCareTemperature.name, Preference::eyeCareTemperature.fallback},
      {"syncApplicationThemes", false},
      {"dockEnabled", false},
      {"dockAutoHide", true},
      {"colorPins", {"#9ccbfb", "#c4b5fd", "#7dcccf", "#e7b899", "#41576b"}},
      {Preference::gap.name, Preference::gap.fallback},
      {"panelHeight", 40},
      {Preference::blur.name, Preference::blur.fallback},
      {Preference::blurRadius.name, Preference::blurRadius.fallback},
      {Preference::windowOpacity.name, Preference::windowOpacity.fallback},
      {Preference::animations.name, Preference::animations.fallback},
      {Preference::animationDuration.name, Preference::animationDuration.fallback},
      {"workspaceCount", 10},
      {Preference::keyboardLayout.name, std::string(Preference::keyboardLayout.fallback)},
      {Preference::cursorSize.name, Preference::cursorSize.fallback},
      {Preference::windowStyle.name, std::string(Preference::windowStyle.fallback)},
      {Preference::mouseScrollSpeed.name, Preference::mouseScrollSpeed.fallback},
      {Preference::touchpadScrollSpeed.name, Preference::touchpadScrollSpeed.fallback},
      {Preference::allowTearing.name, Preference::allowTearing.fallback},
      {Preference::adaptiveSync.name, std::string(Preference::adaptiveSync.fallback)},
      {Preference::directScanout.name, Preference::directScanout.fallback},
      {Preference::hdr.name, Preference::hdr.fallback},
      {Preference::hdrSdrBrightness.name, Preference::hdrSdrBrightness.fallback},
      {"fontFamily", "sans-serif"},
      {"clock24Hour", true},
      {"proxyEnabled", false},
      {"proxyHttp", ""},
      {"proxyHttps", ""},
      {"proxySocks", ""},
      {"proxyBypass", ""},
      {"overview", false},
      {"showHostDetails", false},
      {"virtualOutputSize", "1440x900"},
      {"virtualOutputSizes", {"800x600", "1280x720", "1440x900", "1920x1080"}}};
}

std::optional<Size> parseVirtualOutputSize(std::string_view text) {
  const auto separator = text.find('x');
  if (separator == std::string_view::npos)
    return std::nullopt;
  const auto parse = [](std::string_view digits) -> std::optional<int> {
    int value = 0;
    const auto *end = digits.data() + digits.size();
    const auto result = std::from_chars(digits.data(), end, value);
    if (digits.empty() || result.ec != std::errc() || result.ptr != end)
      return std::nullopt;
    return value;
  };
  const auto width = parse(text.substr(0, separator));
  const auto height = parse(text.substr(separator + 1));
  if (!width || !height || *width < 320 || *width > 7680 || *height < 240 ||
      *height > 4320)
    return std::nullopt;
  return Size(*width, *height);
}

Size virtualOutputSize(const Json &preferences) {
  const auto value = preferences.find("virtualOutputSize");
  if (value != preferences.end() && value->is_string())
    if (const auto size = parseVirtualOutputSize(value->get<std::string>()))
      return *size;
  return *parseVirtualOutputSize(
      defaultDesktopPreferenceValues()["virtualOutputSize"].get<std::string>());
}

std::vector<Size> virtualOutputSizes(const Json &preferences) {
  auto value = preferences.find("virtualOutputSizes");
  const auto defaults = defaultDesktopPreferenceValues();
  if (value == preferences.end() ||
      !validDesktopPreference("virtualOutputSizes", *value))
    value = defaults.find("virtualOutputSizes");
  std::vector<Size> sizes;
  for (const auto &entry : *value)
    sizes.push_back(*parseVirtualOutputSize(entry.get<std::string>()));
  return sizes;
}

Json loadDesktopPreferences() {
  return desktopPreferencesFromStore(readStore());
}

bool saveDesktopPreferences(const Json &changes, std::string *error) {
  if (error)
    error->clear();
  if (!changes.is_object()) {
    setError(error, "Desktop preference changes must be a JSON object.");
    return false;
  }
  for (auto it = changes.begin(); it != changes.end(); ++it) {
    if (!validDesktopPreference(it.key(), it.value())) {
      setError(error, "Invalid desktop preference: " + it.key());
      return false;
    }
  }
  ConfigLock lock(error);
  if (!lock)
    return false;
  auto store = readStore();
  for (auto it = changes.begin(); it != changes.end(); ++it)
    store["preferences"][it.key()] = it.value();
  store["desktopPreferencesImported"] = true;
  return writeStore(store, error);
}

bool resetDesktopPreferences(std::string *error) {
  if (error)
    error->clear();
  ConfigLock lock(error);
  if (!lock)
    return false;
  auto store = readStore();
  store["preferences"] = defaultDesktopPreferenceValues();
  store["desktopPreferencesImported"] = true;
  store["legacyLanguagePreferenceIgnored"] = true;
  return writeStore(store, error);
}

bool hasStoredDesktopPreferences() {
  const auto store = readStore();
  return store.value("desktopPreferencesImported", false) ||
         !store.at("preferences").empty();
}

bool legacyLanguagePreferenceIgnored() {
  return readStore().value("legacyLanguagePreferenceIgnored", false);
}

bool importLegacyDesktopPreferences(const Json &values, bool setupComplete,
                                    std::string *error) {
  if (error)
    error->clear();
  ConfigLock lock(error);
  if (!lock)
    return false;
  if (hasStoredDesktopPreferences())
    return true;
  auto store = readStore();
  auto preferences = defaultDesktopPreferenceValues();
  if (values.is_object()) {
    for (auto it = values.begin(); it != values.end(); ++it) {
      if (validDesktopPreference(it.key(), it.value()))
        preferences[it.key()] = it.value();
    }
  }
  store["preferences"] = std::move(preferences);
  store["setupComplete"] = setupComplete;
  store["desktopPreferencesImported"] = true;
  return writeStore(store, error);
}

Json loadWallpaperSettings() { return wallpaperSettingsFromStore(readStore()); }

bool saveWallpaperSettings(const Json &changes, std::string *error) {
  if (error)
    error->clear();
  if (!changes.is_object()) {
    setError(error, "Wallpaper settings changes must be a JSON object.");
    return false;
  }
  for (auto it = changes.begin(); it != changes.end(); ++it) {
    if (!validWallpaperSetting(it.key(), it.value())) {
      setError(error, "Invalid wallpaper setting: " + it.key());
      return false;
    }
  }
  ConfigLock lock(error);
  if (!lock)
    return false;
  auto store = readStore();
  for (auto it = changes.begin(); it != changes.end(); ++it)
    store["wallpaper"][it.key()] = it.value();
  return writeStore(store, error);
}

bool hasStoredWallpaperSettings() {
  const auto store = readStore();
  return store.contains("wallpaper") && store.at("wallpaper").is_object();
}

bool importLegacyWallpaperSettings(const Json &values, std::string *error) {
  if (error)
    error->clear();
  ConfigLock lock(error);
  if (!lock)
    return false;
  if (hasStoredWallpaperSettings())
    return true;
  auto wallpaper = defaultWallpaperSettings();
  if (values.is_object()) {
    for (auto it = values.begin(); it != values.end(); ++it) {
      if ((it.key() == "history" || it.key() == "favorites") &&
          it.value().is_array()) {
        const std::size_t maximum = it.key() == "history" ? 12 : 256;
        Json normalized = Json::array();
        std::vector<std::string> seen;
        for (const auto &entry : it.value()) {
          if (!isString(entry, 4096) ||
              !fs::path(entry.get<std::string>()).is_absolute())
            continue;
          const auto path = entry.get<std::string>();
          if (std::find(seen.begin(), seen.end(), path) != seen.end())
            continue;
          seen.push_back(path);
          normalized.push_back(path);
          if (normalized.size() >= maximum)
            break;
        }
        wallpaper[it.key()] = std::move(normalized);
      } else if (validWallpaperSetting(it.key(), it.value())) {
        wallpaper[it.key()] = it.value();
      }
    }
  }
  auto store = readStore();
  store["wallpaper"] = std::move(wallpaper);
  return writeStore(store, error);
}

Json loadKeyBindings() {
  const auto store = readStore();
  const auto bindings = store.find("keybindings");
  return bindings != store.end() && bindings->is_object() ? *bindings
                                                          : Json::object();
}

Json loadActionShortcuts() {
  const auto store = readStore();
  const auto shortcuts = store.find("shortcuts");
  return shortcuts != store.end() && shortcuts->is_object() ? *shortcuts
                                                            : Json::object();
}

bool saveKeyBindings(const Json &bindings, std::string *error) {
  if (error)
    error->clear();
  const auto validText = [](const std::string &text, std::size_t maximum) {
    return !text.empty() && text.size() <= maximum &&
           text.find('\0') == std::string::npos;
  };
  if (!bindings.is_object()) {
    setError(error, "Key bindings must be a JSON object.");
    return false;
  }
  for (auto mode = bindings.begin(); mode != bindings.end(); ++mode) {
    if (!mode.value().is_object()) {
      setError(error, "Key bindings of " + mode.key() + " must be an object.");
      return false;
    }
    for (auto it = mode.value().begin(); it != mode.value().end(); ++it)
      if (!validText(it.key(), 80) || !isString(it.value(), 1024) ||
          !validText(it.value().get<std::string>(), 1024)) {
        setError(error, "Invalid key binding: " + it.key());
        return false;
      }
  }
  ConfigLock lock(error);
  if (!lock)
    return false;
  auto store = readStore();
  store["keybindings"] = bindings;
  store.erase("shortcuts");
  return writeStore(store, error);
}

bool importActionShortcuts(const Json &shortcuts, std::string *error) {
  if (error)
    error->clear();
  ConfigLock lock(error);
  if (!lock)
    return false;
  auto store = readStore();
  if (store.contains("keybindings") || store.contains("shortcuts"))
    return true;
  Json imported = Json::object();
  if (shortcuts.is_object())
    for (auto it = shortcuts.begin(); it != shortcuts.end(); ++it)
      if (!it.key().empty() && it.key().size() <= 80 && isString(it.value(), 80))
        imported[it.key()] = it.value();
  store["shortcuts"] = std::move(imported);
  return writeStore(store, error);
}

bool clearKeyBindings(std::string *error) {
  if (error)
    error->clear();
  ConfigLock lock(error);
  if (!lock)
    return false;
  auto store = readStore();
  store.erase("keybindings");
  store.erase("shortcuts");
  return writeStore(store, error);
}

Json loadWindowLayoutSettings(std::string_view templateKey) {
  const auto store = readStore();
  const auto layouts = store.find("windowLayouts");
  if (layouts == store.end() || !layouts->is_object())
    return Json::object();
  const auto settings = layouts->find(templateKey);
  return settings != layouts->end() && settings->is_object() ? *settings
                                                              : Json::object();
}

bool hasStoredWindowLayoutSettings(std::string_view templateKey) {
  const auto store = readStore();
  const auto layouts = store.find("windowLayouts");
  return layouts != store.end() && layouts->is_object() &&
         layouts->contains(std::string(templateKey));
}

bool saveWindowLayoutSettings(std::string_view templateKey,
                              const Json &settings, std::string *error) {
  if (error)
    error->clear();
  if (templateKey.empty() || templateKey.size() > 128 ||
      templateKey.find_first_of("/\\") != std::string_view::npos ||
      templateKey.find('\0') != std::string_view::npos ||
      !settings.is_object() || settings.size() > 128 ||
      settings.dump().size() > 32768) {
    setError(error, "Window layout settings are invalid or oversized.");
    return false;
  }
  ConfigLock lock(error);
  if (!lock)
    return false;
  auto store = readStore();
  store["windowLayouts"][std::string(templateKey)] = settings;
  return writeStore(store, error);
}

Json loadDisplaySettings(std::string_view output) {
  if (output.empty() || output.size() > 255 ||
      output.find('\0') != std::string_view::npos)
    return Json::object();
  const auto store = readStore();
  const auto displays = store.find("displays");
  if (displays == store.end() || !displays->is_object())
    return Json::object();
  const auto settings = displays->find(std::string(output));
  if (settings == displays->end() || !settings->is_object())
    return Json::object();

  Json valid = Json::object();
  for (auto it = settings->begin(); it != settings->end(); ++it) {
    if (it.key() == "width" || it.key() == "height" ||
        it.key() == "refresh") {
      const auto minimum = it.key() == "refresh" ? 0 : 1;
      const auto maximum = it.key() == "refresh" ? 1000000 : 32768;
      if (integerWithin(it.value(), minimum, maximum))
        valid[it.key()] = it.value();
    } else if (it.key() == "scale" && it.value().is_number()) {
      const auto value = it.value().get<double>();
      if (std::isfinite(value) && value >= 1.0 && value <= 3.0)
        valid[it.key()] = value;
    }
  }
  return valid;
}

bool saveDisplaySettings(std::string_view output, const Json &settings,
                         std::string *error) {
  if (error)
    error->clear();
  if (output.empty() || output.size() > 255 ||
      output.find('\0') != std::string_view::npos ||
      !settings.is_object() || settings.empty()) {
    setError(error, "Display settings have an invalid output or value.");
    return false;
  }
  for (auto it = settings.begin(); it != settings.end(); ++it) {
    if (it.key() == "width" || it.key() == "height") {
      if (!integerWithin(it.value(), 1, 32768)) {
        setError(error, "Display dimensions must be between 1 and 32768.");
        return false;
      }
    } else if (it.key() == "refresh") {
      if (!integerWithin(it.value(), 0, 1000000)) {
        setError(error, "Display refresh rate is invalid.");
        return false;
      }
    } else if (it.key() == "scale") {
      if (!it.value().is_number() ||
          !std::isfinite(it.value().get<double>()) ||
          it.value().get<double>() < 1.0 ||
          it.value().get<double>() > 3.0) {
        setError(error, "Display scale must be between 1 and 3.");
        return false;
      }
    } else {
      setError(error, "Unknown display setting: " + it.key());
      return false;
    }
  }

  ConfigLock lock(error);
  if (!lock)
    return false;
  auto store = readStore();
  auto &displays = store["displays"];
  if (!displays.is_object())
    displays = Json::object();
  const std::string outputName(output);
  if (!displays.contains(outputName) && displays.size() >= 64) {
    setError(error, "Too many saved display configurations.");
    return false;
  }
  auto saved = displays.value(outputName, Json::object());
  if (!saved.is_object())
    saved = Json::object();
  for (auto it = settings.begin(); it != settings.end(); ++it)
    saved[it.key()] = it.value();
  displays[outputName] = std::move(saved);
  return writeStore(store, error);
}

bool isDesktopSetupComplete() {
  if (const char *skip = std::getenv("LUDASH_SKIP_SETUP");
      skip && std::string_view(skip) == "1")
    return true;
  const auto store = readStore();
  return store.value("setupComplete", false);
}

bool setDesktopSetupComplete(bool complete, std::string *error) {
  if (error)
    error->clear();
  ConfigLock lock(error);
  if (!lock)
    return false;
  auto store = readStore();
  store["setupComplete"] = complete;
  store["desktopPreferencesImported"] = true;
  return writeStore(store, error);
}

} // namespace LunaDash
