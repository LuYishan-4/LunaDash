#pragma once

#include <memory>
#include <utility>
#include <vector>

namespace LunaDash {

// Keeps signal connections of any kind for as long as their owner lives:
// dropping them disconnects.
class Connections {
public:
  template <typename Connection> void add(Connection connection) {
    kept_.push_back(std::make_shared<Connection>(std::move(connection)));
  }
  void clear() { kept_.clear(); }

private:
  std::vector<std::shared_ptr<void>> kept_;
};

} // namespace LunaDash
