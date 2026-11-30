#pragma once

namespace LunaDash::SessionTuning {


inline constexpr int startupAppsDelayMs = 1200;
// The splash fades out by then even if the shell never draws its wallpaper.
inline constexpr int splashTimeoutMs = 12000;

inline constexpr int shellRestartBaseMs = 250;
inline constexpr int shellRestartMaxMs = 4000;
inline constexpr int shellRestartMaxExponent = 4;

inline constexpr int shellHealthyAfterMs = 10000;
// A shell that went away stays on screen until the new one has drawn its
// wallpaper and, this much later, its panels; or for at most this long.
inline constexpr int shellHoldSettleMs = 500;
inline constexpr int shellHoldTimeoutMs = 12000;

inline constexpr int testSessionPollMs = 50;
inline constexpr int testSessionTimeoutMs = 5000;

} // namespace LunaDash::SessionTuning
