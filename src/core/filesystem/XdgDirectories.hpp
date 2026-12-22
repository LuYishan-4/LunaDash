#pragma once

#include <filesystem>
#include <string_view>
#include <vector>

namespace LunaDash {

// $HOME, else the password database's home directory.
std::filesystem::path homeDirectory();
// $XDG_DATA_HOME, else ~/.local/share.
std::filesystem::path userDataDirectory();
// $XDG_CACHE_HOME, else ~/.cache.
std::filesystem::path userCacheDirectory();
// $XDG_RUNTIME_DIR, else /run/user/<uid>.
std::filesystem::path userRuntimeDirectory();
// $XDG_DATA_DIRS, else /usr/local/share and /usr/share.
std::vector<std::filesystem::path> systemDataDirectories();
// XDG_<name>_DIR from $XDG_CONFIG_HOME/user-dirs.dirs, such as "PICTURES";
// empty when it is not set there.
std::filesystem::path userDirectory(std::string_view name);

} // namespace LunaDash
