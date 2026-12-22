#pragma once

#include "core/Defines.hpp"

#ifndef LUNADASH_SHELL_SOURCE_DIR
#define LUNADASH_SHELL_SOURCE_DIR ""
#endif

#ifndef LUNADASH_ASSET_SOURCE_DIR
#define LUNADASH_ASSET_SOURCE_DIR ""
#endif

namespace LunaDash::BuildConfig {
inline constexpr bool hasXkbRegistry = LUNADASH_HAS_XKBREGISTRY != 0;
inline constexpr const char *version = LUNADASH_VERSION;
inline constexpr const char *commit = LUNADASH_GIT_COMMIT;
} // namespace LunaDash::BuildConfig
