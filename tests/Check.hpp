#pragma once

#include <cstdio>
#include <cstdlib>
#include <filesystem>

// Ends the test, naming the check, when `condition` is false.
#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      std::fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__,    \
                   #condition);                                                \
      std::exit(1);                                                            \
    }                                                                          \
  } while (0)

namespace LunaDash::test {

// Empties the test's own settings and state, which ctest keeps under
// tests/home/<test>.
inline void startClean() {
  for (const char *variable : {"XDG_CONFIG_HOME", "XDG_STATE_HOME"}) {
    const char *value = std::getenv(variable);
    CHECK(value);
    const std::filesystem::path path(value);
    CHECK(path.parent_path().parent_path().filename() == "home" &&
          path.parent_path().parent_path().parent_path().filename() == "tests");
    std::filesystem::remove_all(path);
  }
}

} // namespace LunaDash::test
