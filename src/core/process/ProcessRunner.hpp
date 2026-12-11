#pragma once

#include "core/process/ProcessEnvironment.hpp"

#include <krakenwx/core/EventLoop.hpp>

#include <memory>

#include <chrono>
#include <functional>
#include <spawn.h>
#include <string>
#include <sys/types.h>
#include <vector>

namespace LunaDash {

// posix_spawn attributes for a program the session starts, with `flags`:
// the compositor ignores SIGPIPE, its children get the default back.
// Returns an errno value; on success the caller destroys `attributes`.
int initChildSpawnAttributes(posix_spawnattr_t &attributes, short flags = 0);

struct ProcessResult {
  bool success = false;
  bool exited = false;
  int exitCode = -1;
  int signal = 0;
  std::string output;
};

class ProcessRunner final {
public:
  using Completion = std::function<void(bool, const std::string &)>;
  using DetailedCompletion = std::function<void(const ProcessResult &)>;

  explicit ProcessRunner(kwx::EventLoop &eventLoop, bool collectOutput = true,
                         bool forwardOutput = false);
  ~ProcessRunner();

  ProcessRunner(const ProcessRunner &) = delete;
  ProcessRunner &operator=(const ProcessRunner &) = delete;

  bool run(const std::string &program,
           const std::vector<std::string> &arguments, Completion completion,
           int timeoutMilliseconds = 2500);
  bool run(const std::string &program,
           const std::vector<std::string> &arguments, Completion completion,
           int timeoutMilliseconds, const ProcessEnvironment &environment);
  bool runDetailed(const std::string &program,
                   const std::vector<std::string> &arguments,
                   DetailedCompletion completion,
                   int timeoutMilliseconds = 2500);
  // `input` becomes the child's standard input; the caller still closes it.
  bool runDetailed(const std::string &program,
                   const std::vector<std::string> &arguments,
                   DetailedCompletion completion, int timeoutMilliseconds,
                   const ProcessEnvironment &environment,
                   int input = -1);
  bool busy() const noexcept;
  pid_t processId() const noexcept;
  // The program of the current or last run, for diagnostics.
  const std::string &program() const noexcept;
  void cancel() noexcept;

private:
  void onTimer();
  // Collects the child if it has exited; true once the run is finished.
  bool reap();
  void drainOutput(uint32_t mask);
  void finish(bool success, bool hasStatus = false, int status = 0);
  void stopSources();
  void terminateChild();
  bool runWithEnvironment(const std::string &program,
                          const std::vector<std::string> &arguments,
                          DetailedCompletion completion, int timeoutMilliseconds,
                          const ProcessEnvironment *environment, int input = -1);

  kwx::EventLoop &eventLoop_;
  std::string program_;
  const bool collectOutput_ = true;
  const bool forwardOutput_ = false;
  std::unique_ptr<kwx::EventLoop::Source> outputSource_;
  // The child's exit wakes the loop through its pidfd. The timer enforces a
  // deadline, and polls for the exit only where there is no pidfd.
  std::unique_ptr<kwx::EventLoop::Source> exitSource_;
  std::unique_ptr<kwx::EventLoop::Timer> timerSource_;
  int pidFd_ = -1;
  int outputFd_ = -1;
  pid_t childPid_ = -1;
  bool busy_ = false;
  bool failed_ = false;
  int timerIntervalMilliseconds_ = 10;
  std::chrono::steady_clock::time_point deadline_{};
  std::string output_;
  DetailedCompletion completion_;
};

} // namespace LunaDash
