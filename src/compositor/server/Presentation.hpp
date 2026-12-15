#pragma once

#include "core/json/JsonAccess.hpp"

#include "krakenwx/wayland/output/Output.hpp"
#include "krakenwx/wayland/server/Surface.hpp"

namespace LunaDash {

// How outputs present frames, from the desktop preferences: the game-facing
// half of the display (tearing, variable refresh, direct scanout, HDR).
struct PresentationPreferences {
  enum class AdaptiveSync { Off, Fullscreen, Always };

  bool allowTearing = true;
  AdaptiveSync adaptiveSync = AdaptiveSync::Fullscreen;
  bool directScanout = true;
  bool hdr = false;
  // With HDR: SDR white, in nits.
  int sdrWhite = 203;

  friend bool operator==(const PresentationPreferences &,
                         const PresentationPreferences &) = default;
};

PresentationPreferences presentationPreferences(const Json &preferences);

struct PresentationChoice {
  kwx::wayland::PresentMode mode = kwx::wayland::PresentMode::Vsync;
  kwx::wayland::ContentType type = kwx::wayland::ContentType::None;
};

// What an output presents with while `fullscreen` (the surface of the window
// filling it, or null) is shown: tearing when that window asks for it,
// variable refresh as the preferences say, and its content type. The output
// falls back to vsync for a mode it lacks.
PresentationChoice choosePresentation(const PresentationPreferences &preferences,
                                      const kwx::wayland::SurfaceState *fullscreen);

// HDR10 metadata for a display that reaches `maxLuminance` nits.
kwx::wayland::HdrMetadata hdrMetadata(float maxLuminance);

} // namespace LunaDash
