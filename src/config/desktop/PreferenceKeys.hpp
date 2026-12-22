#pragma once

#include <nlohmann/json.hpp>

#include <string>
#include <string_view>

namespace LunaDash {


template <typename T> struct PreferenceKey {
  const char *name;
  T fallback;
};

namespace Preference {
inline constexpr PreferenceKey<bool> eyeCare{"eyeCare", false};
inline constexpr PreferenceKey<int> eyeCareTemperature{"eyeCareTemperature", 4500};
inline constexpr PreferenceKey<bool> blur{"blur", true};
inline constexpr PreferenceKey<int> blurRadius{"blurRadius", 18};
inline constexpr PreferenceKey<int> windowOpacity{"windowOpacity", 90};
// A frame around the focused window, in the accent or a colour of its own ("#rrggbb").
inline constexpr PreferenceKey<bool> focusFrame{"focusFrame", true};
inline constexpr PreferenceKey<std::string_view> focusFrameColor{"focusFrameColor", ""};
inline constexpr PreferenceKey<bool> animations{"animations", true};
inline constexpr PreferenceKey<int> animationDuration{"animationDuration", 220};
// Between windows, and between the windows and the screen's edges.
inline constexpr PreferenceKey<int> gap{"gap", 12};
inline constexpr PreferenceKey<int> outerGap{"outerGap", 12};
// Dragging a tile's corner: the neighbours make room (split resize), or the
// window alone takes the size and the others stay.
inline constexpr PreferenceKey<bool> resizeFillsGaps{"resizeFillsGaps", false};
inline constexpr PreferenceKey<int> cursorSize{"cursorSize", 24};
inline constexpr PreferenceKey<std::string_view> keyboardLayout{"keyboardLayout", "us"};
// Percent of the distance the device reports.
inline constexpr PreferenceKey<int> mouseScrollSpeed{"mouseScrollSpeed", 100};
inline constexpr PreferenceKey<int> touchpadScrollSpeed{"touchpadScrollSpeed", 100};

// Games and other fullscreen windows (compositor/server/Presentation.hpp).
// Tear when a fullscreen window asks to (tearing-control), for lower latency.
inline constexpr PreferenceKey<bool> allowTearing{"allowTearing", true};
// Variable refresh rate: off, fullscreen (while a window fills the display) or always.
inline constexpr PreferenceKey<std::string_view> adaptiveSync{"adaptiveSync", "fullscreen"};
// Shows a fullscreen window's frames without compositing them when the display takes them.
inline constexpr PreferenceKey<bool> directScanout{"directScanout", true};
// HDR10 output on displays that support it.
inline constexpr PreferenceKey<bool> hdr{"hdr", false};
// With HDR: how bright SDR white is, in nits.
inline constexpr PreferenceKey<int> hdrSdrBrightness{"hdrSdrBrightness", 203};

// Unset until changed: each device has defaults of its own.
struct PointerMotionKeys {
  const char *speed;
  const char *acceleration;
  const char *naturalScroll;
};
inline constexpr PointerMotionKeys mouseMotion{
    "mouseSpeed", "mouseAcceleration", "mouseNaturalScroll"};
inline constexpr PointerMotionKeys touchpadMotion{
    "touchpadSpeed", "touchpadAcceleration", "touchpadNaturalScroll"};
inline constexpr const char *touchpadTap = "touchpadTap";
inline constexpr const char *touchpadDisableWhileTyping = "touchpadDisableWhileTyping";
} // namespace Preference

template <typename T>
T preferenceValue(const nlohmann::json &preferences, const PreferenceKey<T> &key) {
  return preferences.value(key.name, key.fallback);
}

inline std::string preferenceValue(const nlohmann::json &preferences,
                                   const PreferenceKey<std::string_view> &key) {
  return preferences.value(key.name, std::string(key.fallback));
}

} // namespace LunaDash
