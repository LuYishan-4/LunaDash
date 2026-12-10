#include "compositor/window/WindowIcon.hpp"

#include <cstdint>

#include <gdk-pixbuf/gdk-pixbuf.h>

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
  // ARGB to the RGBA rows a pixbuf takes.
  const auto count = static_cast<std::size_t>(area(*best));
  std::vector<guint8> rgba(count * 4);
  for (std::size_t i = 0; i < count; ++i) {
    const std::uint32_t argb = best->pixels[i];
    rgba[i * 4] = (argb >> 16) & 0xff;
    rgba[i * 4 + 1] = (argb >> 8) & 0xff;
    rgba[i * 4 + 2] = argb & 0xff;
    rgba[i * 4 + 3] = (argb >> 24) & 0xff;
  }
  auto *pixbuf = gdk_pixbuf_new_from_data(
      rgba.data(), GDK_COLORSPACE_RGB, TRUE, 8, best->width, best->height,
      best->width * 4, nullptr, nullptr);
  if (!pixbuf)
    return false;
  const bool saved =
      gdk_pixbuf_save(pixbuf, path.c_str(), "png", nullptr, nullptr);
  g_object_unref(pixbuf);
  return saved;
}

} // namespace LunaDash
