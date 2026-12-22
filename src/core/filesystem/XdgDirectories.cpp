#include "core/filesystem/XdgDirectories.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <string>

#include <pwd.h>
#include <unistd.h>

namespace LunaDash {
namespace {

// An absolute path from the environment; the specification ignores others.
std::filesystem::path absoluteEnvironment(const char *name) {
  const char *value = std::getenv(name);
  if (!value || *value != '/')
    return {};
  return value;
}

std::filesystem::path baseDirectory(const char *variable,
                                    const char *fallback) {
  auto directory = absoluteEnvironment(variable);
  return directory.empty() ? homeDirectory() / fallback : directory;
}

} // namespace

std::filesystem::path homeDirectory() {
  if (const char *home = std::getenv("HOME"); home && *home)
    return home;
  if (const passwd *entry = getpwuid(getuid()); entry && entry->pw_dir)
    return entry->pw_dir;
  return "/";
}

std::filesystem::path userDataDirectory() {
  return baseDirectory("XDG_DATA_HOME", ".local/share");
}

std::filesystem::path userCacheDirectory() {
  return baseDirectory("XDG_CACHE_HOME", ".cache");
}

std::filesystem::path userRuntimeDirectory() {
  auto directory = absoluteEnvironment("XDG_RUNTIME_DIR");
  return directory.empty()
             ? std::filesystem::path("/run/user") / std::to_string(getuid())
             : directory;
}

std::vector<std::filesystem::path> systemDataDirectories() {
  std::vector<std::filesystem::path> directories;
  const char *value = std::getenv("XDG_DATA_DIRS");
  const std::string_view list =
      value && *value ? value : "/usr/local/share:/usr/share";
  std::size_t start = 0;
  while (start <= list.size()) {
    const auto end = std::min(list.find(':', start), list.size());
    const auto entry = list.substr(start, end - start);
    if (entry.starts_with('/'))
      directories.emplace_back(entry);
    start = end + 1;
  }
  return directories;
}

std::filesystem::path userDirectory(std::string_view name) {
  std::ifstream file(baseDirectory("XDG_CONFIG_HOME", ".config") /
                     "user-dirs.dirs");
  const std::string key = "XDG_" + std::string(name) + "_DIR=\"";
  std::string line;
  while (std::getline(file, line)) {
    if (!line.starts_with(key) || !line.ends_with('"'))
      continue;
    std::string value;
    for (std::size_t index = key.size(); index + 1 < line.size(); ++index) {
      if (line[index] == '\\' && index + 2 < line.size())
        ++index;
      value.push_back(line[index]);
    }
    if (value.starts_with("$HOME/"))
      return homeDirectory() / value.substr(6);
    if (value == "$HOME")
      return homeDirectory();
    if (value.starts_with('/'))
      return value;
  }
  return {};
}

} // namespace LunaDash
