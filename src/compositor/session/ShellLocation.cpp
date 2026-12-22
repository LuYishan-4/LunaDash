#include "compositor/session/ShellLocation.hpp"

#include "core/filesystem/XdgDirectories.hpp"
#include "core/process/ExecutableLookup.hpp"

#include <filesystem>
#include <system_error>
#include <vector>

namespace LunaDash {
namespace {

std::string locateDataFile(const std::string &relativePath) {
  const auto relative = std::filesystem::path(relativePath);
  const auto findIn =
      [&relative](const std::filesystem::path &base) -> std::string {
    const auto candidate = base / relative;
    std::error_code error;
    if (!std::filesystem::is_regular_file(candidate, error) || error)
      return {};
    return candidate.string();
  };
  if (auto path = findIn(userDataDirectory()); !path.empty())
    return path;
  for (const auto &directory : systemDataDirectories())
    if (auto path = findIn(directory); !path.empty())
      return path;
  return {};
}

} // namespace

std::string locateSessionShell() {
  std::vector<std::filesystem::path> candidates{
      (std::filesystem::path(executableDirectory()) / "../share/lunadash/shell")
          .lexically_normal()};
  if (*LUNADASH_SHELL_SOURCE_DIR)
    candidates.emplace_back(LUNADASH_SHELL_SOURCE_DIR);
  if (const auto found = locateDataFile("lunadash/shell/shell.slint"); !found.empty())
    candidates.push_back(std::filesystem::path(found).parent_path());
  for (const auto &directory : candidates)
    if (fileExists((directory / "shell.slint").string()))
      return directory.string();
  return {};
}

std::string findSlintLu() {
  const auto directory = std::filesystem::path(executableDirectory());
  for (const auto &candidate :
       {(directory / "../libexec/lunadash/slintlu").lexically_normal(),
        directory / "slintlu/release/slintlu"})
    if (fileIsExecutable(candidate.string()))
      return candidate.string();
  if (auto path = findExecutable("slintlu"); !path.empty())
    return path;
  const auto home = homeDirectory();
  for (const auto &candidate :
       {home / ".cargo/bin/slintlu", home / ".local/bin/slintlu"})
    if (fileIsExecutable(candidate.string()))
      return candidate.string();
  return {};
}

} // namespace LunaDash
