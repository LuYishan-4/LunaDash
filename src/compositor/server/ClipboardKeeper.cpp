#include "compositor/server/ClipboardKeeper.hpp"

#include "core/log/Log.hpp"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>

namespace LunaDash {

namespace {

constexpr std::size_t kMaximumMimeTypes = 128;
constexpr std::size_t kMaximumBytes = 64 * 1024 * 1024;
constexpr auto kCaptureTimeout = std::chrono::seconds(10);

bool setNonBlocking(int fd) {
  const int flags = ::fcntl(fd, F_GETFL);
  return flags >= 0 && ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) >= 0;
}

// A reader that went away must not kill the compositor with SIGPIPE.
ssize_t writeWithoutSigpipe(int fd, const void *data, std::size_t size) {
  sigset_t pipeSignal;
  sigset_t oldMask;
  sigset_t pending;
  sigemptyset(&pipeSignal);
  sigaddset(&pipeSignal, SIGPIPE);
  if (const int error = ::pthread_sigmask(SIG_BLOCK, &pipeSignal, &oldMask)) {
    errno = error;
    return -1;
  }
  const bool alreadyPending =
      ::sigpending(&pending) == 0 && sigismember(&pending, SIGPIPE);
  const auto result = ::write(fd, data, size);
  const int error = errno;
  if (result < 0 && error == EPIPE && !alreadyPending) {
    timespec none{};
    while (::sigtimedwait(&pipeSignal, nullptr, &none) < 0 && errno == EINTR) {
    }
  }
  ::pthread_sigmask(SIG_SETMASK, &oldMask, nullptr);
  errno = error;
  return result;
}

} // namespace

// The kept copy: the selection while no application has a newer one.
class ClipboardKeeper::Kept final : public kwx::wayland::DataSource {
public:
  Kept(ClipboardKeeper &keeper,
       std::map<std::string, std::shared_ptr<const std::string>> data)
      : keeper_(keeper), data_(std::move(data)) {
    for (const auto &entry : data_)
      addMimeType(entry.first);
  }
  void send(const std::string &mime, kwx::UniqueFd fd) override {
    keeper_.send(mime, std::move(fd));
  }
  std::shared_ptr<const std::string> data(const std::string &mime) const {
    const auto found = data_.find(mime);
    return found == data_.end() ? nullptr : found->second;
  }

private:
  ClipboardKeeper &keeper_;
  std::map<std::string, std::shared_ptr<const std::string>> data_;
};

// Reading a new selection, one pipe per type.
struct ClipboardKeeper::Capture {
  struct Read {
    std::string mime;
    kwx::UniqueFd fd;
    std::string bytes;
    std::unique_ptr<kwx::EventLoop::Source> source;
  };
  kwx::wayland::DataSource *source = nullptr;
  std::vector<Read> reads;
  std::size_t pending = 0;
  std::size_t total = 0;
  std::unique_ptr<kwx::EventLoop::Timer> timeout;
  kwx::Signal<>::Connection sourceDestroying;
};

// Sending the kept copy to a client that pastes it.
struct ClipboardKeeper::Write {
  kwx::UniqueFd fd;
  std::shared_ptr<const std::string> bytes;
  std::size_t offset = 0;
  std::unique_ptr<kwx::EventLoop::Source> source;
};

ClipboardKeeper::ClipboardKeeper(kwx::EventLoop &loop, kwx::wayland::Seat &seat)
    : loop_(loop), seat_(seat) {
  selectionChanged_ =
      seat.selectionChanged.connect([this] { selectionChanged(); });
}

ClipboardKeeper::~ClipboardKeeper() {
  selectionChanged_.disconnect();
  cancel();
  writes_.clear();
  if (kept_ && seat_.selection() == kept_.get())
    seat_.setSelection(nullptr);
}

void ClipboardKeeper::selectionChanged() {
  auto *source = seat_.selection();
  if (kept_ && source == kept_.get())
    return;
  cancel();
  // A newer selection replaced the kept copy.
  kept_.reset();
  if (!source)
    return;
  std::vector<std::string> mimes;
  for (const auto &mime : source->mimeTypes())
    if (!mime.empty() && std::ranges::find(mimes, mime) == mimes.end())
      mimes.push_back(mime);
  if (mimes.empty() || mimes.size() > kMaximumMimeTypes) {
    logWarning("Could not keep a clipboard selection with %zu types.",
               mimes.size());
    return;
  }
  capture_ = std::make_unique<Capture>();
  capture_->source = source;
  capture_->sourceDestroying = source->destroying.connect([this] { cancel(); });
  capture_->timeout = loop_.timer([this] {
    logWarning("Timed out while keeping the clipboard.");
    cancel();
  });
  capture_->timeout->armAfter(kCaptureTimeout);
  capture_->reads.resize(mimes.size());
  for (std::size_t index = 0; index < mimes.size(); ++index) {
    int fds[2];
    if (::pipe2(fds, O_CLOEXEC) < 0 || !setNonBlocking(fds[0])) {
      logWarning("Could not make a clipboard pipe: %s.", std::strerror(errno));
      cancel();
      return;
    }
    auto &read = capture_->reads[index];
    read.mime = mimes[index];
    read.fd = kwx::UniqueFd(fds[0]);
    ++capture_->pending;
    read.source = loop_.watch(
        read.fd.get(), kwx::EventLoop::Readable | kwx::EventLoop::Hangup,
        [this, capture = capture_.get(), index](std::uint32_t) {
          this->read(*capture, index);
        });
    source->send(read.mime, kwx::UniqueFd(fds[1]));
    if (!capture_)
      return;
  }
}

void ClipboardKeeper::read(Capture &capture, std::size_t index) {
  if (capture_.get() != &capture)
    return;
  auto &read = capture.reads[index];
  char buffer[8192];
  while (true) {
    const auto count = ::read(read.fd.get(), buffer, sizeof(buffer));
    if (count > 0) {
      const auto bytes = static_cast<std::size_t>(count);
      if (bytes > kMaximumBytes - capture.total) {
        logWarning("The clipboard selection is over 64 MiB; it is not kept.");
        cancel();
        return;
      }
      read.bytes.append(buffer, bytes);
      capture.total += bytes;
      continue;
    }
    if (count == 0) {
      read.source.reset();
      read.fd = kwx::UniqueFd();
      if (--capture.pending == 0)
        finish();
      return;
    }
    if (errno == EINTR)
      continue;
    if (errno == EAGAIN || errno == EWOULDBLOCK)
      return;
    logWarning("Could not read the clipboard: %s.", std::strerror(errno));
    cancel();
    return;
  }
}

void ClipboardKeeper::finish() {
  auto capture = std::move(capture_);
  if (seat_.selection() != capture->source)
    return;
  std::map<std::string, std::shared_ptr<const std::string>> data;
  for (auto &read : capture->reads)
    data.emplace(read.mime,
                 std::make_shared<const std::string>(std::move(read.bytes)));
  auto kept = std::make_unique<Kept>(*this, std::move(data));
  auto *source = kept.get();
  kept_ = std::move(kept);
  seat_.setSelection(source);
}

void ClipboardKeeper::cancel() { capture_.reset(); }

void ClipboardKeeper::send(const std::string &mime, kwx::UniqueFd fd) {
  auto bytes = kept_ ? kept_->data(mime) : nullptr;
  if (!bytes || !setNonBlocking(fd.get()))
    return;
  auto owned = std::make_unique<Write>();
  auto *write = owned.get();
  write->fd = std::move(fd);
  write->bytes = std::move(bytes);
  write->source = loop_.watch(
      write->fd.get(), kwx::EventLoop::Writable | kwx::EventLoop::Hangup,
      [this, write](std::uint32_t) { this->write(*write); });
  writes_.push_back(std::move(owned));
}

void ClipboardKeeper::write(Write &write) {
  while (write.offset < write.bytes->size()) {
    const auto count =
        writeWithoutSigpipe(write.fd.get(), write.bytes->data() + write.offset,
                            write.bytes->size() - write.offset);
    if (count > 0) {
      write.offset += static_cast<std::size_t>(count);
      continue;
    }
    if (count < 0 && errno == EINTR)
      continue;
    if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
      return;
    break;
  }
  std::erase_if(writes_, [&](const auto &entry) { return entry.get() == &write; });
}

} // namespace LunaDash
