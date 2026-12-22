#include "compositor/ipc/ControlServer.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <functional>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace LunaDash {
namespace {




[[noreturn]] void throwSystemError(const char *operation) {
  throw std::system_error(errno, std::generic_category(), operation);
}

bool isStaleOwnedSocket(const std::string &path) {
  struct stat status{};
  if (::lstat(path.c_str(), &status) != 0)
    return errno == ENOENT;
  return S_ISSOCK(status.st_mode) && status.st_uid == ::geteuid();
}

bool removeStaleSocket(const std::string &path) {
  if (!isStaleOwnedSocket(path))
    return false;

  const int probe = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (probe < 0)
    return false;

  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
  const int result =
      ::connect(probe, reinterpret_cast<sockaddr *>(&address), sizeof(address));
  const int connectError = errno;
  ::close(probe);
  if (result == 0 || (connectError != ECONNREFUSED && connectError != ENOENT))
    return false;

  struct stat current{};
  if (::lstat(path.c_str(), &current) != 0)
    return errno == ENOENT;
  if (!S_ISSOCK(current.st_mode) || current.st_uid != ::geteuid())
    return false;
  return ::unlink(path.c_str()) == 0 || errno == ENOENT;
}

void removeOwnedSocket(const std::string &path, unsigned long long device,
                       unsigned long long inode) {
  struct stat current{};
  if (::lstat(path.c_str(), &current) == 0 && S_ISSOCK(current.st_mode) &&
      current.st_uid == ::geteuid() &&
      static_cast<unsigned long long>(current.st_dev) == device &&
      static_cast<unsigned long long>(current.st_ino) == inode)
    ::unlink(path.c_str());
}
} // namespace

struct ControlServer::Client {
  int fd = -1;
  std::unique_ptr<kwx::EventLoop::Source> socketSource;
  std::unique_ptr<kwx::EventLoop::Timer> timeoutSource;
  std::string request;
  std::string response;
  std::size_t responseOffset = 0;
  std::vector<std::string> events;
};

ControlServer::ControlServer(kwx::EventLoop &eventLoop, std::string socketPath,
                             RequestHandler handler, SubscribeHandler subscribe)
    : eventLoop_(eventLoop), socketPath_(std::move(socketPath)),
      handler_(std::move(handler)), subscribe_(std::move(subscribe)) {
  if (!handler_ || socketPath_.empty())
    throw std::invalid_argument(
        "ControlServer requires an event loop, path, and handler");

  sockaddr_un address{};
  if (socketPath_.size() >= sizeof(address.sun_path))
    throw std::length_error("LunaDash control socket path is too long");
  address.sun_family = AF_UNIX;
  std::memcpy(address.sun_path, socketPath_.c_str(), socketPath_.size() + 1);

  listenerFd_ =
      ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  if (listenerFd_ < 0)
    throwSystemError("create LunaDash control socket");

  if (::bind(listenerFd_, reinterpret_cast<sockaddr *>(&address),
             sizeof(address)) != 0) {
    int error = errno;
    if (error == EADDRINUSE && removeStaleSocket(socketPath_)) {
      if (::bind(listenerFd_, reinterpret_cast<sockaddr *>(&address),
                 sizeof(address)) == 0)
        error = 0;
      else
        error = errno;
    }
    if (error != 0) {
      ::close(listenerFd_);
      listenerFd_ = -1;
      throw std::system_error(error, std::generic_category(),
                              "bind LunaDash control socket");
    }
  }

  try {
    updateSocketOwnership();
  } catch (...) {
    ::close(listenerFd_);
    listenerFd_ = -1;
    throw;
  }
  if (::chmod(socketPath_.c_str(), S_IRUSR | S_IWUSR) != 0 ||
      ::listen(listenerFd_, 16) != 0) {
    const int error = errno;
    ::close(listenerFd_);
    listenerFd_ = -1;
    removeOwnedSocket(socketPath_, socketDevice_, socketInode_);
    throw std::system_error(error, std::generic_category(),
                            "prepare LunaDash control socket");
  }

  listenerSource_ = eventLoop_.watch(
      listenerFd_, kwx::EventLoop::Readable, [this](std::uint32_t mask) {
        if ((mask & (kwx::EventLoop::Error | kwx::EventLoop::Hangup)) == 0)
          acceptPendingConnections();
      });
  if (!listenerSource_) {
    const int error = errno;
    ::close(listenerFd_);
    listenerFd_ = -1;
    removeOwnedSocket(socketPath_, socketDevice_, socketInode_);
    throw std::system_error(error == 0 ? ENOMEM : error,
                            std::generic_category(),
                            "register LunaDash control socket");
  }
}

ControlServer::~ControlServer() {
  while (!clients_.empty())
    closeClient(clients_.begin()->second.get());
  listenerSource_.reset();
  if (listenerFd_ >= 0)
    ::close(listenerFd_);

  removeOwnedSocket(socketPath_, socketDevice_, socketInode_);
}

void ControlServer::serveClient(Client *client, uint32_t mask) {
  if ((mask & kwx::EventLoop::Error) != 0 ||
      ((mask & kwx::EventLoop::Hangup) != 0 && (mask & kwx::EventLoop::Readable) == 0)) {
    closeClient(client);
    return;
  }

  if ((mask & kwx::EventLoop::Readable) != 0 &&
      (client->response.empty() || !client->events.empty())) {
    char bytes[4096];
    for (;;) {
      const ssize_t count = ::recv(client->fd, bytes, sizeof(bytes), 0);
      if (count > 0) {
        client->request.append(bytes, static_cast<std::size_t>(count));
        if (client->request.size() > 65536) {
          closeClient(client);
          return;
        }
        const auto newline = client->request.find('\n');
        if (newline != std::string::npos && !client->events.empty()) {
          // A subscriber only listens; ignore anything it sends.
          client->request.clear();
          continue;
        }
        if (newline != std::string::npos && subscribe_) {
          std::optional<Subscription> subscription;
          try {
            subscription =
                subscribe_(std::string_view(client->request.data(), newline));
          } catch (...) {
          }
          if (subscription && subscription->events.empty()) {
            client->response = std::move(subscription->reply);
            client->response.push_back('\n');
            client->socketSource->setEvents(kwx::EventLoop::Writable);
            break;
          }
          if (subscription) {
            client->events = std::move(subscription->events);
            client->request.clear();
            // Subscribers live as long as they like.
            client->timeoutSource->disarm();
            client->response = std::move(subscription->reply);
            client->response.push_back('\n');
            if (!flushClient(client))
              return;
            continue;
          }
        }
        if (newline != std::string::npos) {
          try {
            client->response =
                handler_(std::string_view(client->request.data(), newline));
          } catch (const std::exception &) {
            client->response = "{\"error\":\"Control handler failed\"}";
          } catch (...) {
            client->response = "{\"error\":\"Control handler failed\"}";
          }
          client->response.push_back('\n');
          client->socketSource->setEvents(kwx::EventLoop::Writable);
          break;
        }
        if (static_cast<std::size_t>(count) < sizeof(bytes))
          break;
        continue;
      }
      if (count == 0) {
        closeClient(client);
        return;
      }
      if (errno == EINTR)
        continue;
      if (errno == EAGAIN || errno == EWOULDBLOCK)
        break;
      closeClient(client);
      return;
    }
  }

  if (!client->events.empty()) {
    if ((mask & kwx::EventLoop::Hangup) != 0) {
      closeClient(client);
      return;
    }
    if ((mask & kwx::EventLoop::Writable) != 0)
      flushClient(client);
    return;
  }

  if ((mask & kwx::EventLoop::Hangup) != 0 && client->response.empty()) {
    closeClient(client);
    return;
  }

  if ((mask & kwx::EventLoop::Writable) != 0 && !client->response.empty()) {
    while (client->responseOffset < client->response.size()) {
      const ssize_t count = ::send(
          client->fd, client->response.data() + client->responseOffset,
          client->response.size() - client->responseOffset, MSG_NOSIGNAL);
      if (count > 0) {
        client->responseOffset += static_cast<std::size_t>(count);
        continue;
      }
      if (count < 0 && errno == EINTR)
        continue;
      if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
        return;
      closeClient(client);
      return;
    }
    closeClient(client);
  }
}

void ControlServer::acceptPendingConnections() {
  for (;;) {
    const int fd =
        ::accept4(listenerFd_, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (fd < 0) {
      if (errno == EINTR)
        continue;
      if (errno == EAGAIN || errno == EWOULDBLOCK)
        return;
      return;
    }

    auto client = std::make_unique<Client>();
    auto *connection = client.get();
    client->fd = fd;
    // Both may close, and so destroy, the client.
    client->socketSource = eventLoop_.watch(
        fd, kwx::EventLoop::Readable,
        [this, connection](std::uint32_t mask) { serveClient(connection, mask); });
    client->timeoutSource =
        eventLoop_.timer([this, connection] { closeClient(connection); });
    if (!client->socketSource || !client->timeoutSource) {
      client->socketSource.reset();
      ::close(fd);
      continue;
    }
    client->timeoutSource->armAfter(std::chrono::seconds(3));
    clients_.emplace(fd, std::move(client));
  }
}

bool ControlServer::flushClient(Client *client) {
  while (client->responseOffset < client->response.size()) {
    const ssize_t count = ::send(
        client->fd, client->response.data() + client->responseOffset,
        client->response.size() - client->responseOffset, MSG_NOSIGNAL);
    if (count > 0) {
      client->responseOffset += static_cast<std::size_t>(count);
      continue;
    }
    if (count < 0 && errno == EINTR)
      continue;
    if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      // The rest goes out when the socket can take it.
      client->socketSource->setEvents(kwx::EventLoop::Readable |
                                      kwx::EventLoop::Writable);
      return true;
    }
    closeClient(client);
    return false;
  }
  client->response.clear();
  client->responseOffset = 0;
  client->socketSource->setEvents(kwx::EventLoop::Readable);
  return true;
}

void ControlServer::broadcast(std::string_view event, const std::string &line) {
  std::vector<Client *> subscribers;
  for (const auto &[fd, client] : clients_)
    if (std::ranges::find(client->events, event) != client->events.end())
      subscribers.push_back(client.get());
  for (auto *client : subscribers) {
    if (client->response.size() - client->responseOffset + line.size() >
        4 * 1024 * 1024) {
      closeClient(client);
      continue;
    }
    client->response += line;
    client->response.push_back('\n');
    flushClient(client);
  }
}

bool ControlServer::subscribed(std::string_view event) const {
  for (const auto &[fd, client] : clients_)
    if (std::ranges::find(client->events, event) != client->events.end())
      return true;
  return false;
}

void ControlServer::closeClient(Client *client) {
  if (!client)
    return;
  const int fd = client->fd;
  const auto found = clients_.find(fd);
  if (found == clients_.end()) {
    client->socketSource.reset();
    client->timeoutSource.reset();
    if (fd >= 0)
      ::close(fd);
    client->fd = -1;
    return;
  }
  auto owned = std::move(found->second);
  clients_.erase(found);
  owned->socketSource.reset();
  owned->timeoutSource.reset();
  if (owned->fd >= 0)
    ::close(owned->fd);
  owned->fd = -1;
}

void ControlServer::updateSocketOwnership() {
  struct stat status{};
  if (::lstat(socketPath_.c_str(), &status) != 0)
    throwSystemError("inspect LunaDash control socket");
  if (!S_ISSOCK(status.st_mode) || status.st_uid != ::geteuid())
    throw std::system_error(EPERM, std::generic_category(),
                            "verify LunaDash control socket ownership");
  socketDevice_ = static_cast<unsigned long long>(status.st_dev);
  socketInode_ = static_cast<unsigned long long>(status.st_ino);
}

} // namespace LunaDash
