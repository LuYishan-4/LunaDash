#pragma once

#include <nlohmann/json.hpp>

#include <optional>
#include <string>
#include <string_view>

namespace LunaDash {

// A TOML document as JSON (dates become strings). Nothing when it is invalid:
// `error` then says where and why.
std::optional<nlohmann::json> parseToml(std::string_view text,
                                        std::string *error = nullptr);

// `text` changed to hold `contents`: only the values that differ are touched,
// so comments, order and spacing stay. Where that cannot be done, the document
// is written anew. JSON nulls and empty objects are left out. Nothing when
// `text` is invalid or `contents` is not an object TOML can hold.
std::optional<std::string> updateToml(std::string_view text,
                                      const nlohmann::json &contents,
                                      std::string *error = nullptr);

} // namespace LunaDash
