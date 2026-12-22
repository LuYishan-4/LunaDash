#pragma once

#include <string>
#include <string_view>

namespace LunaDash {

// The SHA-256 digest of `data` in lower-case hex.
std::string sha256Hex(std::string_view data);

} // namespace LunaDash
