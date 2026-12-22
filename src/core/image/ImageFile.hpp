#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace LunaDash {

// 8-bit RGBA with straight alpha, rows packed.
struct Image {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> rgba;
};

// A PNG, JPEG, WebP, GIF (its first frame) or BMP file, sampled down to at
// most `maxSide` pixels on its longer side. nullopt when it cannot be read.
std::optional<Image> readImage(const std::filesystem::path &path, int maxSide);
bool writePng(const std::filesystem::path &path, int width, int height,
              const std::uint8_t *rgba);

} // namespace LunaDash
