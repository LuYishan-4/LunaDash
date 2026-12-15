#pragma once

// The build defines both (meson.build); these fallbacks only serve tools that read a file
// without the build's flags.
#ifndef LUDASH_VERSION
#define LUDASH_VERSION "unknown"
#endif
#ifndef LUDASH_GIT_COMMIT
#define LUDASH_GIT_COMMIT "unknown"
#endif
