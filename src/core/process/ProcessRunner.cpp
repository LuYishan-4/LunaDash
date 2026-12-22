#include "core/process/ProcessRunner.hpp"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <string_view>
#include <utility>

extern char **environ;

namespace LunaDash {

int initChildSpawnAttributes(posix_spawnattr_t &attributes, short flags) {
  if (const int error = ::posix_spawnattr_init(&attributes))
    return error;
  sigset_t defaults;
  sigemptyset(&defaults);
  sigaddset(&defaults, SIGPIPE);
  int error = ::posix_spawnattr_setsigdefault(&attributes, &defaults);
  if (error == 0)
    error = ::posix_spawnattr_setflags(
        &attributes, static_cast<short>(flags | POSIX_SPAWN_SETSIGDEF));
  if (error != 0)
    ::posix_spawnattr_destroy(&attributes);
  return error;
}
namespace {
constexpr std::size_t kMaximumOutput = 64 * 1024;
constexpr std::size_t kMaximumDrainPerDispatch = 64 * 1024;
constexpr int kReapIntervalMilliseconds = 10;

bool containsNullByte(const std::string &value) {
  return value.find('\0') != std::string::npos;
}


void resetInheritedPriority(pid_t child) {
  errno = 0;
  const int current = ::getpriority(PRIO_PROCESS, 0);
  if (errno != 0 || current >= 0)
    return;
  ::setpriority(PRIO_PROCESS, static_cast<id_t>(child), 0);
}

// A descriptor that becomes readable when `child` exits, or -1 where the
// kernel (before Linux 5.3) or its headers have no pidfd_open.
int openPidFd(pid_t child) {
#ifdef SYS_pidfd_open
  return static_cast<int>(::syscall(SYS_pidfd_open, child, 0));
#else
  (void)child;
  return -1;
#endif
}

void closeDescriptor(int &fd) {
  if (fd < 0)
    return;
  ::close(fd);
  fd = -1;
}
} // namespace

ProcessRunner::ProcessRunner(kwx::EventLoop &eventLoop, bool collectOutput,
                             bool forwardOutput)
    : eventLoop_(eventLoop), collectOutput_(collectOutput),
      forwardOutput_(forwardOutput) {}

ProcessRunner::~ProcessRunner() {
  completion_ = {};
  stopSources();
  terminateChild();
  if (childPid_ > 0) {
    int status = 0;
    while (::waitpid(childPid_, &status, 0) < 0 && errno == EINTR) {
    }
    childPid_ = -1;
  }
}

bool ProcessRunner::run(const std::string &program,
                        const std::vector<std::string> &arguments,
                        Completion completion, int timeoutMilliseconds) {
  if (!completion)
    return false;
  return runDetailed(
      program, arguments,
      [completion = std::move(completion)](const ProcessResult &result) {
        completion(result.success, result.output);
      },
      timeoutMilliseconds);
}

bool ProcessRunner::run(const std::string &program,
                        const std::vector<std::string> &arguments,
                        Completion completion, int timeoutMilliseconds,
                        const ProcessEnvironment &environment) {
  if (!completion)
    return false;
  return runDetailed(
      program, arguments,
      [completion = std::move(completion)](const ProcessResult &result) {
        completion(result.success, result.output);
      },
      timeoutMilliseconds, environment);
}

bool ProcessRunner::runDetailed(const std::string &program,
                                const std::vector<std::string> &arguments,
                                DetailedCompletion completion,
                                int timeoutMilliseconds) {
  return runWithEnvironment(program, arguments, std::move(completion),
                            timeoutMilliseconds, nullptr);
}

bool ProcessRunner::runDetailed(const std::string &program,
                                const std::vector<std::string> &arguments,
                                DetailedCompletion completion,
                                int timeoutMilliseconds,
                                const ProcessEnvironment &environment,
                                int input) {
  return runWithEnvironment(program, arguments, std::move(completion),
                            timeoutMilliseconds, &environment, input);
}

bool ProcessRunner::runWithEnvironment(
    const std::string &program, const std::vector<std::string> &arguments,
    DetailedCompletion completion, int timeoutMilliseconds,
    const ProcessEnvironment *environmentOverride, int input) {
  if (busy_ || program.empty() || containsNullByte(program) ||
      !completion ||
      std::any_of(arguments.begin(), arguments.end(), containsNullByte))
    return false;
  if (environmentOverride)
    for (const auto &[name, value] : *environmentOverride)
      if (name.empty() || name.find('=') != std::string::npos ||
          containsNullByte(name) || containsNullByte(value))
        return false;
  program_ = program;

  int pipeFds[2] = {-1, -1};
  if (!forwardOutput_) {
    if (::pipe2(pipeFds, O_CLOEXEC) != 0)
      return false;
    const int readFlags = ::fcntl(pipeFds[0], F_GETFL, 0);
    if (readFlags < 0 ||
        ::fcntl(pipeFds[0], F_SETFL, readFlags | O_NONBLOCK) < 0) {
      closeDescriptor(pipeFds[0]);
      closeDescriptor(pipeFds[1]);
      return false;
    }
  }

  std::vector<std::string> argumentStorage;
  argumentStorage.reserve(arguments.size() + 1);
  argumentStorage.push_back(program);
  argumentStorage.insert(argumentStorage.end(), arguments.begin(),
                         arguments.end());
  std::vector<char *> argv;
  argv.reserve(argumentStorage.size() + 1);
  for (auto &argument : argumentStorage)
    argv.push_back(argument.data());
  argv.push_back(nullptr);

  // Output that is parsed comes from the C locale, so it is stable English. Programs whose
  // output is not collected (the session shell, desktop applications) keep the user's
  // locale, or they would lose their translations.
  const bool parsedOutput = collectOutput_;
  std::vector<std::string> environmentStorage;
  if (environmentOverride) {
    for (const auto &[name, value] : *environmentOverride) {
      if (parsedOutput && name == "LC_ALL")
        continue;
      environmentStorage.push_back(name + "=" + value);
    }
  } else {
    for (char **entry = environ; entry && *entry; ++entry) {
      if (parsedOutput && std::string_view(*entry).starts_with("LC_ALL="))
        continue;
      environmentStorage.emplace_back(*entry);
    }
  }
  if (parsedOutput)
    environmentStorage.emplace_back("LC_ALL=C");
  std::vector<char *> environment;
  environment.reserve(environmentStorage.size() + 1);
  for (auto &entry : environmentStorage)
    environment.push_back(entry.data());
  environment.push_back(nullptr);

  posix_spawn_file_actions_t actions;
  int spawnError = ::posix_spawn_file_actions_init(&actions);
  const bool actionsInitialized = spawnError == 0;
  if (spawnError == 0 && input >= 0)
    spawnError =
        ::posix_spawn_file_actions_adddup2(&actions, input, STDIN_FILENO);
  if (spawnError == 0 && !forwardOutput_)
    spawnError =
        ::posix_spawn_file_actions_adddup2(&actions, pipeFds[1], STDOUT_FILENO);
  if (spawnError == 0 && !forwardOutput_)
    spawnError =
        ::posix_spawn_file_actions_adddup2(&actions, pipeFds[1], STDERR_FILENO);
  if (spawnError == 0 && !forwardOutput_ && pipeFds[0] != STDOUT_FILENO &&
      pipeFds[0] != STDERR_FILENO)
    spawnError = ::posix_spawn_file_actions_addclose(&actions, pipeFds[0]);
  if (spawnError == 0 && !forwardOutput_ && pipeFds[1] != STDOUT_FILENO &&
      pipeFds[1] != STDERR_FILENO)
    spawnError = ::posix_spawn_file_actions_addclose(&actions, pipeFds[1]);

  // A display manager such as greetd starts the session on a VT, which makes
  // that VT the controlling terminal of everything the session launches. An
  // interactive shell started by an application (Electron apps read the
  // login shell's environment this way) would then be stopped by SIGTTIN
  // forever. Children start in their own session without a terminal.
  posix_spawnattr_t attributes;
  const bool attributesInitialized =
      spawnError == 0 &&
      (spawnError = initChildSpawnAttributes(attributes, POSIX_SPAWN_SETSID)) ==
          0;

  pid_t child = -1;
  if (spawnError == 0)
    spawnError = ::posix_spawnp(&child, program.c_str(), &actions, &attributes,
                                argv.data(), environment.data());
  if (attributesInitialized)
    ::posix_spawnattr_destroy(&attributes);
  if (actionsInitialized)
    ::posix_spawn_file_actions_destroy(&actions);
  closeDescriptor(pipeFds[1]);
  if (spawnError != 0) {
    closeDescriptor(pipeFds[0]);
    return false;
  }

  resetInheritedPriority(child);
  childPid_ = child;
  outputFd_ = pipeFds[0];
  output_.clear();
  failed_ = false;
  busy_ = true;
  completion_ = std::move(completion);
  deadline_ = timeoutMilliseconds <= 0
                  ? std::chrono::steady_clock::time_point::max()
                  : std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(
                            std::clamp(timeoutMilliseconds, 1, 60000));
  timerIntervalMilliseconds_ =
      timeoutMilliseconds <= 0 ? 100 : kReapIntervalMilliseconds;

  if (outputFd_ >= 0)
    outputSource_ = eventLoop_.watch(
        outputFd_,
        kwx::EventLoop::Readable | kwx::EventLoop::Hangup |
            kwx::EventLoop::Error,
        [this](std::uint32_t mask) { drainOutput(mask); });
  pidFd_ = openPidFd(child);
  if (pidFd_ >= 0)
    exitSource_ = eventLoop_.watch(pidFd_, kwx::EventLoop::Readable,
                                   [this](std::uint32_t) { reap(); });
  if (!exitSource_)
    closeDescriptor(pidFd_);
  // With a pidfd, a child without a timeout needs no timer at all.
  const bool hasDeadline =
      deadline_ != std::chrono::steady_clock::time_point::max();
  const bool needsTimer = !exitSource_ || hasDeadline;
  const int firstTimer = exitSource_ ? std::clamp(timeoutMilliseconds, 1, 60000)
                                     : timerIntervalMilliseconds_;
  if (needsTimer)
    timerSource_ = eventLoop_.timer([this] { onTimer(); });
  if (timerSource_)
    timerSource_->armAfter(std::chrono::milliseconds(firstTimer));
  if ((!forwardOutput_ && !outputSource_) || (needsTimer && !timerSource_)) {
    failed_ = true;
    terminateChild();
    int status = 0;
    pid_t waited = -1;
    do {
      waited = ::waitpid(childPid_, &status, 0);
    } while (waited < 0 && errno == EINTR);
    childPid_ = -1;
    finish(false, waited > 0, status);
    return true;
  }
  return true;
}

bool ProcessRunner::busy() const noexcept { return busy_; }

pid_t ProcessRunner::processId() const noexcept { return childPid_; }

const std::string &ProcessRunner::program() const noexcept { return program_; }

void ProcessRunner::cancel() noexcept {
  if (!busy_)
    return;
  failed_ = true;
  terminateChild();
  // The exit arrives through the pidfd; without one, poll for it soon.
  if (!exitSource_ && timerSource_)
    timerSource_->armAfter(std::chrono::milliseconds(kReapIntervalMilliseconds));
}

void ProcessRunner::onTimer() {
  if (reap())
    return;
  const auto now = std::chrono::steady_clock::now();
  if (deadline_ != std::chrono::steady_clock::time_point::max()) {
    if (now >= deadline_) {
      failed_ = true;
      terminateChild();
    } else if (exitSource_) {
      // Woken a little early: wait out the rest of the deadline.
      timerSource_->armAfter(
          std::chrono::ceil<std::chrono::milliseconds>(deadline_ - now));
      return;
    }
  }
  // Without a pidfd the timer keeps polling for the exit.
  if (!exitSource_ && timerSource_)
    timerSource_->armAfter(
        std::chrono::milliseconds(timerIntervalMilliseconds_));
}

bool ProcessRunner::reap() {
  int status = 0;
  const pid_t result = ::waitpid(childPid_, &status, WNOHANG);
  if (result == childPid_) {
    childPid_ = -1;
    drainOutput(0);
    const bool success =
        !failed_ && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    finish(success, true, status);
    return true;
  }
  if (result < 0 && errno != EINTR) {
    failed_ = true;
    childPid_ = -1;
    finish(false);
    return true;
  }
  return false;
}

void ProcessRunner::drainOutput(uint32_t mask) {
  if (outputFd_ < 0)
    return;

  std::array<char, 4096> buffer{};
  bool closePipe = false;
  std::size_t drained = 0;
  for (;;) {
    const ssize_t count = ::read(outputFd_, buffer.data(), buffer.size());
    if (count > 0) {
      const auto received = static_cast<std::size_t>(count);
      drained += received;
      if (collectOutput_) {
        const auto available = kMaximumOutput - output_.size();
        output_.append(buffer.data(), std::min(available, received));
        if (received > available) {
          failed_ = true;
          terminateChild();
          break;
        }
      }
      if (drained >= kMaximumDrainPerDispatch)
        break;
      continue;
    }
    if (count == 0) {
      closePipe = true;
      break;
    }
    if (errno == EINTR)
      continue;
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      closePipe = (mask & (kwx::EventLoop::Hangup | kwx::EventLoop::Error)) != 0;
      if (mask & kwx::EventLoop::Error) {
        failed_ = true;
        terminateChild();
      }
      break;
    }
    failed_ = true;
    terminateChild();
    closePipe = true;
    break;
  }

  if (closePipe) {
    outputSource_.reset();
    closeDescriptor(outputFd_);
  }
}

void ProcessRunner::finish(bool success, bool hasStatus, int status) {
  stopSources();
  childPid_ = -1;
  busy_ = false;
  failed_ = false;
  auto completion = std::move(completion_);
  completion_ = {};
  ProcessResult result;
  result.success = success;
  if (hasStatus && WIFEXITED(status)) {
    result.exited = true;
    result.exitCode = WEXITSTATUS(status);
  } else if (hasStatus && WIFSIGNALED(status)) {
    result.signal = WTERMSIG(status);
  }
  result.output = std::move(output_);
  output_.clear();
  if (completion)
    completion(result);
}

void ProcessRunner::stopSources() {
  outputSource_.reset();
  timerSource_.reset();
  exitSource_.reset();
  closeDescriptor(pidFd_);
  closeDescriptor(outputFd_);
}

void ProcessRunner::terminateChild() {
  if (childPid_ > 0)
    ::kill(childPid_, SIGKILL);
}

} // namespace LunaDash
