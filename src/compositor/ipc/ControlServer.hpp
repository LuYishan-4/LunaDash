#pragma once

#include <krakenwx/core/EventLoop.hpp>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace LunaDash {

class ControlServer final {
public:
  using RequestHandler = std::function<std::string(std::string_view)>;

  struct Subscription {
    std::string reply;
    std::vector<std::string> events;
  };
  using SubscribeHandler =
      std::function<std::optional<Subscription>(std::string_view)>;

  ControlServer(kwx::EventLoop &eventLoop, std::string socketPath,
                RequestHandler handler, SubscribeHandler subscribe = {});
  ~ControlServer();

  ControlServer(const ControlServer &) = delete;
  ControlServer &operator=(const ControlServer &) = delete;

  void broadcast(std::string_view event, const std::string &line);
  bool subscribed(std::string_view event) const;

private:
  struct Client;

  void acceptPendingConnections();
  void serveClient(Client *client, uint32_t mask);
  void closeClient(Client *client);

  bool flushClient(Client *client);
  void updateSocketOwnership();

  kwx::EventLoop &eventLoop_;
  std::unique_ptr<kwx::EventLoop::Source> listenerSource_;
  int listenerFd_ = -1;
  std::string socketPath_;
  RequestHandler handler_;
  SubscribeHandler subscribe_;
  std::map<int, std::unique_ptr<Client>> clients_;
  unsigned long long socketDevice_ = 0;
  unsigned long long socketInode_ = 0;
};

} // namespace LunaDash
