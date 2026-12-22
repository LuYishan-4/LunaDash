#pragma once

#include <string>

namespace LunaDash {

// The directory holding the session shell's shell.slint: next to the executable first (also
// a staged/relocated installation in CI), then the build's LunaDash-Shell checkout and the
// XDG data directories. Empty when no shell is installed.
std::string locateSessionShell();

// The SlintLu revision installed with LunaDash (libexec/lunadash/slintlu, or the build
// tree's copy) first: it is the one built with this LunaDash. Then PATH and the
// places `cargo install` uses.
std::string findSlintLu();

} // namespace LunaDash
