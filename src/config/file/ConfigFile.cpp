#include "config/file/ConfigFile.hpp"

#include "config/file/FormerFiles.hpp"
#include "core/filesystem/FileIo.hpp"
#include "core/log/Log.hpp"
#include "core/toml/Toml.hpp"

#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace LunaDash {
namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;

constexpr std::size_t kMaximumBytes = 1024 * 1024;

void setError(std::string *error, std::string message) {
  if (error)
    *error = std::move(message);
}

fs::path baseDirectory(const char *variable, const char *fallback) {
  if (const char *value = std::getenv(variable);
      value && *value && fs::path(value).is_absolute())
    return value;
  if (const char *home = std::getenv("HOME"); home && *home)
    return fs::path(home) / fallback;
  return {};
}

fs::path configPath() {
  const auto root = baseDirectory("XDG_CONFIG_HOME", ".config");
  return root.empty() ? root : root / "LunaDash/config.toml";
}

fs::path statePath() {
  const auto root = baseDirectory("XDG_STATE_HOME", ".local/state");
  return root.empty() ? root : root / "lunadash/state.toml";
}

// Set once the former files were taken over, or there was nothing to do.
std::atomic_bool formerFilesDone{false};

bool needsFormerFiles() {
  std::error_code error;
  return !configPath().empty() && !fs::exists(configPath(), error) && !fs::exists(statePath(), error) &&
         hasFormerFiles(configPath().parent_path().parent_path());
}

void takeOverFormerFiles() {
  if (formerFilesDone.exchange(true) || !needsFormerFiles())
    return;
  const auto former =
      readFormerFiles(configPath().parent_path().parent_path());
  std::string error;
  if (!configFile().write(former.config, &error) ||
      !stateFile().write(former.state, &error))
    logWarning("Could not take over the former settings: %s", error.c_str());
  else
    logInfo("The settings are in %s now; the former files are kept.",
            configPath().c_str());
}

} // namespace

ConfigLock::ConfigLock(std::string *error) {
  const auto path = configPath();
  if (path.empty()) {
    setError(error, "Could not locate the XDG configuration directory.");
    return;
  }
  if (!createDirectories(path.parent_path(), error))
    return;
  const auto lockPath = path.string() + ".lock";
  descriptor_ = ::open(lockPath.c_str(),
                       O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (descriptor_ < 0) {
    setError(error, "Could not open " + lockPath + ".");
    return;
  }
  while (::flock(descriptor_, LOCK_EX) != 0) {
    if (errno == EINTR)
      continue;
    setError(error, "Could not lock the settings.");
    ::close(descriptor_);
    descriptor_ = -1;
    return;
  }
  takeOverFormerFiles();
}

ConfigLock::~ConfigLock() {
  if (descriptor_ >= 0) {
    ::flock(descriptor_, LOCK_UN);
    ::close(descriptor_);
  }
}

ConfigFile::ConfigFile(fs::path (*locate)()) : locate_(locate) {
  contents_.values = std::make_shared<const Json>(Json::object());
}

ConfigFile::Contents ConfigFile::read() {
  if (!formerFilesDone.load(std::memory_order_acquire)) {
    if (needsFormerFiles())
      ConfigLock lock(nullptr);
    formerFilesDone.store(true, std::memory_order_release);
  }
  const auto path = locate_();
  Identity identity;
  struct stat status{};
  if (!path.empty() && ::stat(path.c_str(), &status) == 0 &&
      S_ISREG(status.st_mode))
    identity = {true,
                static_cast<std::uint64_t>(status.st_dev),
                static_cast<std::uint64_t>(status.st_ino),
                static_cast<std::int64_t>(status.st_size),
                static_cast<std::int64_t>(status.st_mtim.tv_sec),
                static_cast<std::int64_t>(status.st_mtim.tv_nsec)};
  std::lock_guard lock(mutex_);
  if (path == readPath_ && identity == identity_)
    return contents_;
  if (path != readPath_)
    contents_.values = std::make_shared<const Json>(Json::object());
  // A file replaced after the stat keeps the older identity, so the next call
  // reads it again.
  readPath_ = path;
  identity_ = identity;
  ++contents_.generation;
  contents_.error.clear();
  if (!identity.exists) {
    contents_.values = std::make_shared<const Json>(Json::object());
    return contents_;
  }
  const auto text = readFile(path, kMaximumBytes);
  auto values =
      text ? parseToml(*text, &contents_.error) : std::optional<Json>();
  if (!text)
    contents_.error = "it cannot be read, or is larger than 1 MiB";
  if (values)
    contents_.values = std::make_shared<const Json>(std::move(*values));
  else
    logWarning("%s is invalid, %s", path.c_str(), contents_.error.c_str());
  return contents_;
}

bool ConfigFile::write(const Json &values, std::string *error) {
  auto path = locate_();
  if (path.empty()) {
    setError(error, "Could not locate the XDG directories.");
    return false;
  }
  // Through a link, as dotfile managers make them, the file it points to.
  std::error_code linkError;
  if (fs::is_symlink(path, linkError))
    path = fs::weakly_canonical(path, linkError);
  std::string text;
  std::error_code existsError;
  if (fs::exists(path, existsError)) {
    const auto current = readFile(path, kMaximumBytes);
    if (!current) {
      setError(error, "Could not read " + path.string() + ".");
      return false;
    }
    text = *current;
  }
  std::string problem;
  const auto updated = updateToml(text, values, &problem);
  if (!updated) {
    setError(error, path.string() + ": " + problem);
    return false;
  }
  return *updated == text ||
         writeFileAtomically(path, *updated, error,
                             fs::perms::owner_read | fs::perms::owner_write);
}

ConfigFile &configFile() {
  static ConfigFile file(&configPath);
  return file;
}

ConfigFile &stateFile() {
  static ConfigFile file(&statePath);
  return file;
}

Json readConfigTable(const std::string &name) {
  const auto values = configFile().read().values;
  const auto table = values->find(name);
  return table != values->end() && table->is_object() ? *table : Json::object();
}

bool writeConfigTable(const std::string &name, Json table, std::string *error) {
  ConfigLock lock(error);
  if (!lock)
    return false;
  auto values = *configFile().read().values;
  values[name] = std::move(table);
  return configFile().write(values, error);
}

} // namespace LunaDash
