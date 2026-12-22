#pragma once

// The build defines both (meson.build); these fallbacks only serve tools that read a file
// without the build's flags.
#ifndef LUNADASH_VERSION
#define LUNADASH_VERSION "unknown"
#endif
#ifndef LUNADASH_GIT_COMMIT
#define LUNADASH_GIT_COMMIT "unknown"
#endif
