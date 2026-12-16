#include "compositor/commands/CommandArguments.hpp"

#include "core/json/JsonAccess.hpp"
#include "core/text/Text.hpp"

#include <charconv>
#include <cstdint>

namespace LunaDash {

std::optional<int> parseInteger(std::string_view text) {
  int value = 0;
  const auto *begin = text.data();
  const auto *end = text.data() + text.size();
  const auto result = std::from_chars(begin, end, value);
  if (text.empty() || result.ec != std::errc() || result.ptr != end)
    return std::nullopt;
  return value;
}

std::optional<int> textWindowId(const std::string &text) {
  const auto id = parseInteger(trimmed(text));
  if (!id || *id <= 0)
    return std::nullopt;
  return id;
}

} // namespace LunaDash
