#include "core/text/Pattern.hpp"

#include <optional>
#include <regex>

namespace LunaDash {
namespace {
std::optional<std::regex> compile(const std::string &pattern) {
  try {
    return std::regex(pattern, std::regex::ECMAScript);
  } catch (const std::regex_error &) {
    return std::nullopt;
  }
}
} // namespace

bool patternIsValid(const std::string &pattern) {
  return compile(pattern).has_value();
}

bool patternMatches(const std::string &pattern, const std::string &subject,
                    bool *valid) {
  const auto regex = compile(pattern);
  if (valid)
    *valid = regex.has_value();
  return regex && std::regex_search(subject, *regex);
}

} // namespace LunaDash
