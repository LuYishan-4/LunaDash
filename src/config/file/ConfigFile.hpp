#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>

namespace LunaDash {

// Holds $XDG_CONFIG_HOME/LunaDash/config.toml.lock while a setting is read,
// changed and written. Takes over the former JSON files when there is neither
// a config.toml nor a state.toml yet.
class ConfigLock final {
public:
  explicit ConfigLock(std::string *error);
  ~ConfigLock();
  ConfigLock(const ConfigLock &) = delete;
  ConfigLock &operator=(const ConfigLock &) = delete;

  explicit operator bool() const { return descriptor_ >= 0; }

private:
  int descriptor_ = -1;
};

// A TOML file, parsed again only when it changes.
class ConfigFile final {
public:
  explicit ConfigFile(std::filesystem::path (*locate)());

  struct Contents {
    // Empty without a file. A file that became invalid keeps what it had.
    std::shared_ptr<const nlohmann::json> values;
    // Bumped whenever the file changes; 0 before there ever was one.
    std::uint64_t generation = 0;
    // Why the file is invalid.
    std::string error;
  };

  std::filesystem::path path() const { return locate_(); }
  Contents read();
  // Needs a ConfigLock. Changes only the values that differ, and leaves an
  // invalid file alone.
  bool write(const nlohmann::json &values, std::string *error);

private:
  struct Identity {
    bool exists = false;
    std::uint64_t device = 0;
    std::uint64_t inode = 0;
    std::int64_t size = 0;
    std::int64_t seconds = 0;
    std::int64_t nanoseconds = 0;
    bool operator==(const Identity &) const = default;
  };

  std::filesystem::path (*locate_)();
  std::mutex mutex_;
  std::filesystem::path readPath_;
  Identity identity_;
  Contents contents_;
};

// Every setting: $XDG_CONFIG_HOME/LunaDash/config.toml, which users edit too.
ConfigFile &configFile();
// What LunaDash remembers by itself: $XDG_STATE_HOME/lunadash/state.toml.
ConfigFile &stateFile();

// One table of config.toml; empty when it is missing.
nlohmann::json readConfigTable(const std::string &name);
bool writeConfigTable(const std::string &name, nlohmann::json table,
                      std::string *error);

} // namespace LunaDash
