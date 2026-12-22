#include "compositor/window/WindowIcon.hpp"

#include "core/image/ImageFile.hpp"

#include <cstdint>

namespace LunaDash {

bool writeWindowIcon(const std::vector<kwx::xproto::Icon> &icons,
                     const std::string &path) {
  constexpr int largest = 128;
  const kwx::xproto::Icon *best = nullptr;
  const auto area = [](const kwx::xproto::Icon &icon) {
    return std::int64_t{icon.width} * icon.height;
  };
  const auto fits = [](const kwx::xproto::Icon &icon) {
    return icon.width <= largest && icon.height <= largest;
  };
  for (const auto &icon : icons) {
    if (icon.width <= 0 || icon.height <= 0 ||
        icon.pixels.size() < static_cast<std::size_t>(area(icon)))
      continue;
    if (!best || (fits(icon) && (!fits(*best) || area(icon) > area(*best))) ||
        (!fits(icon) && !fits(*best) && area(icon) < area(*best)))
      best = &icon;
  }
  if (!best)
    return false;
  // ARGB to RGBA rows.
  const auto count = static_cast<std::size_t>(area(*best));
  std::vector<std::uint8_t> rgba(count * 4);
  for (std::size_t i = 0; i < count; ++i) {
    const std::uint32_t argb = best->pixels[i];
    rgba[i * 4] = (argb >> 16) & 0xff;
    rgba[i * 4 + 1] = (argb >> 8) & 0xff;
    rgba[i * 4 + 2] = argb & 0xff;
    rgba[i * 4 + 3] = (argb >> 24) & 0xff;
  }
  return writePng(path, best->width, best->height, rgba.data());
}

} // namespace LunaDash
