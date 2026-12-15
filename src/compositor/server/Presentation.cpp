#include "compositor/server/Presentation.hpp"

#include "config/desktop/PreferenceKeys.hpp"

#include <algorithm>

namespace LunaDash {

using kwx::wayland::ContentType;
using kwx::wayland::PresentMode;
using SurfaceContentType = kwx::wayland::SurfaceState::ContentType;

PresentationPreferences presentationPreferences(const Json &preferences) {
  PresentationPreferences result;
  result.allowTearing = preferenceValue(preferences, Preference::allowTearing);
  const std::string adaptiveSync =
      preferenceValue(preferences, Preference::adaptiveSync);
  result.adaptiveSync =
      adaptiveSync == "off"      ? PresentationPreferences::AdaptiveSync::Off
      : adaptiveSync == "always" ? PresentationPreferences::AdaptiveSync::Always
                                 : PresentationPreferences::AdaptiveSync::Fullscreen;
  result.directScanout = preferenceValue(preferences, Preference::directScanout);
  result.hdr = preferenceValue(preferences, Preference::hdr);
  result.sdrWhite =
      std::clamp(preferenceValue(preferences, Preference::hdrSdrBrightness), 80, 500);
  return result;
}

PresentationChoice choosePresentation(const PresentationPreferences &preferences,
                                      const kwx::wayland::SurfaceState *fullscreen) {
  using AdaptiveSync = PresentationPreferences::AdaptiveSync;
  PresentationChoice choice;
  if (fullscreen && fullscreen->tearing && preferences.allowTearing)
    choice.mode = PresentMode::Tearing;
  else if (preferences.adaptiveSync == AdaptiveSync::Always ||
           (fullscreen && preferences.adaptiveSync == AdaptiveSync::Fullscreen))
    choice.mode = PresentMode::Adaptive;
  if (fullscreen) {
    switch (fullscreen->contentType) {
    case SurfaceContentType::Game: choice.type = ContentType::Game; break;
    case SurfaceContentType::Video: choice.type = ContentType::Video; break;
    case SurfaceContentType::Photo: choice.type = ContentType::Photo; break;
    case SurfaceContentType::None: break;
    }
  }
  return choice;
}

kwx::wayland::HdrMetadata hdrMetadata(float maxLuminance) {
  kwx::wayland::HdrMetadata metadata;
  // BT.2020 primaries (red, green, blue) and the D65 white point.
  metadata.primaries = {0.708f, 0.292f, 0.170f, 0.797f,
                        0.131f, 0.046f, 0.3127f, 0.3290f};
  metadata.maxLuminance = maxLuminance;
  metadata.minLuminance = 0.005f;
  metadata.maxContentLight = maxLuminance;
  metadata.maxFrameAverageLight = maxLuminance / 2;
  return metadata;
}

} // namespace LunaDash
