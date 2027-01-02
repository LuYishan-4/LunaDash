#include "core/image/ImageFile.hpp"

#include "core/filesystem/FileIo.hpp"

#include <gif_lib.h>
#include <png.h>
#include <turbojpeg.h>
#include <webp/decode.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>

namespace LunaDash {
namespace {

constexpr std::size_t kMaximumFileBytes = 256u << 20;
constexpr std::int64_t kMaximumPixels = 64 << 20;

bool fits(std::int64_t width, std::int64_t height) {
  return width > 0 && height > 0 && width * height <= kMaximumPixels;
}

// Nearest samples down to `maxSide` on the longer side.
Image sampled(Image image, int maxSide) {
  const int longer = std::max(image.width, image.height);
  if (longer <= maxSide)
    return image;
  Image result;
  result.width = std::max(1, image.width * maxSide / longer);
  result.height = std::max(1, image.height * maxSide / longer);
  result.rgba.resize(std::size_t(result.width) * result.height * 4);
  for (int y = 0; y < result.height; ++y) {
    const int sourceY = y * image.height / result.height;
    for (int x = 0; x < result.width; ++x) {
      const int sourceX = x * image.width / result.width;
      std::memcpy(
          &result.rgba[(std::size_t(y) * result.width + x) * 4],
          &image.rgba[(std::size_t(sourceY) * image.width + sourceX) * 4], 4);
    }
  }
  return result;
}

std::optional<Image> readPng(const std::string &data) {
  png_image png{};
  png.version = PNG_IMAGE_VERSION;
  if (!png_image_begin_read_from_memory(&png, data.data(), data.size()))
    return std::nullopt;
  if (!fits(png.width, png.height)) {
    png_image_free(&png);
    return std::nullopt;
  }
  png.format = PNG_FORMAT_RGBA;
  Image image{int(png.width), int(png.height), {}};
  image.rgba.resize(PNG_IMAGE_SIZE(png));
  if (!png_image_finish_read(&png, nullptr, image.rgba.data(), 0, nullptr)) {
    png_image_free(&png);
    return std::nullopt;
  }
  return image;
}

// The TurboJPEG API of libjpeg-turbo 3 (its header defines TJ_NUMINIT), or that
// of 2.1, which Ubuntu 26.04 ships.
class JpegDecoder {
public:
  explicit JpegDecoder(const std::string &data)
      : bytes_(reinterpret_cast<const unsigned char *>(data.data())),
        size_(data.size()) {}

  bool readHeader() {
    if (!handle_)
      return false;
#ifdef TJ_NUMINIT
    if (tj3DecompressHeader(handle_.get(), bytes_, size_) != 0)
      return false;
    width = tj3Get(handle_.get(), TJPARAM_JPEGWIDTH);
    height = tj3Get(handle_.get(), TJPARAM_JPEGHEIGHT);
    colorspace = tj3Get(handle_.get(), TJPARAM_COLORSPACE);
    return true;
#else
    int subsampling = 0;
    return tjDecompressHeader3(handle_.get(), bytes_, size_, &width, &height,
                               &subsampling, &colorspace) == 0;
#endif
  }

  // `image` has the scaled size and room for its pixels.
  bool decode(Image &image, [[maybe_unused]] tjscalingfactor scale,
              int pixelFormat) {
#ifdef TJ_NUMINIT
    return tj3SetScalingFactor(handle_.get(), scale) == 0 &&
           tj3Decompress8(handle_.get(), bytes_, size_, image.rgba.data(), 0,
                          pixelFormat) == 0;
#else
    // Derives the scale from the size asked for.
    return tjDecompress2(handle_.get(), bytes_, size_, image.rgba.data(),
                         image.width, 0, image.height, pixelFormat, 0) == 0;
#endif
  }

  int width = 0;
  int height = 0;
  int colorspace = 0;

private:
  struct Destroy {
    void operator()(void *handle) const {
#ifdef TJ_NUMINIT
      tj3Destroy(handle);
#else
      tjDestroy(handle);
#endif
    }
  };

#ifdef TJ_NUMINIT
  std::unique_ptr<void, Destroy> handle_{tj3Init(TJINIT_DECOMPRESS)};
#else
  std::unique_ptr<void, Destroy> handle_{tjInitDecompress()};
#endif
  const unsigned char *bytes_;
  std::size_t size_;
};

std::optional<Image> readJpeg(const std::string &data, int maxSide) {
  JpegDecoder decoder(data);
  if (!decoder.readHeader())
    return std::nullopt;
  const int width = decoder.width;
  const int height = decoder.height;
  if (!fits(width, height))
    return std::nullopt;
  // The smallest scale that still covers maxSide decodes the fewest pixels.
  tjscalingfactor scale{1, 1};
  for (const int denominator : {8, 4, 2})
    if (std::max(width, height) / denominator >= maxSide) {
      scale = {1, denominator};
      break;
    }
  const bool cmyk =
      decoder.colorspace == TJCS_CMYK || decoder.colorspace == TJCS_YCCK;
  Image image{TJSCALED(width, scale), TJSCALED(height, scale), {}};
  image.rgba.resize(std::size_t(image.width) * image.height * 4);
  if (!decoder.decode(image, scale, cmyk ? TJPF_CMYK : TJPF_RGBA))
    return std::nullopt;
  // Adobe's CMYK is stored inverted.
  if (cmyk)
    for (std::size_t at = 0; at < image.rgba.size(); at += 4) {
      const unsigned black = image.rgba[at + 3];
      for (int channel = 0; channel < 3; ++channel)
        image.rgba[at + channel] = static_cast<std::uint8_t>(
            (image.rgba[at + channel] * black + 127) / 255);
      image.rgba[at + 3] = 255;
    }
  return image;
}

std::optional<Image> readWebp(const std::string &data, int maxSide) {
  WebPDecoderConfig config;
  const auto *bytes = reinterpret_cast<const std::uint8_t *>(data.data());
  if (!WebPInitDecoderConfig(&config) ||
      WebPGetFeatures(bytes, data.size(), &config.input) != VP8_STATUS_OK)
    return std::nullopt;
  const int width = config.input.width;
  const int height = config.input.height;
  if (!fits(width, height))
    return std::nullopt;
  const int longer = std::max(width, height);
  Image image{width, height, {}};
  if (longer > maxSide) {
    image.width = std::max(1, width * maxSide / longer);
    image.height = std::max(1, height * maxSide / longer);
    config.options.use_scaling = 1;
    config.options.scaled_width = image.width;
    config.options.scaled_height = image.height;
  }
  image.rgba.resize(std::size_t(image.width) * image.height * 4);
  config.output.colorspace = MODE_RGBA;
  config.output.is_external_memory = 1;
  config.output.u.RGBA.rgba = image.rgba.data();
  config.output.u.RGBA.stride = image.width * 4;
  config.output.u.RGBA.size = image.rgba.size();
  if (WebPDecode(bytes, data.size(), &config) != VP8_STATUS_OK)
    return std::nullopt;
  return image;
}

std::optional<Image> readGif(const std::filesystem::path &path) {
  int error = 0;
  const std::unique_ptr<GifFileType, void (*)(GifFileType *)> gif(
      DGifOpenFileName(path.c_str(), &error),
      [](GifFileType *file) { DGifCloseFile(file, nullptr); });
  if (!gif || DGifSlurp(gif.get()) != GIF_OK || gif->ImageCount < 1)
    return std::nullopt;
  const SavedImage &frame = gif->SavedImages[0];
  const ColorMapObject *colors =
      frame.ImageDesc.ColorMap ? frame.ImageDesc.ColorMap : gif->SColorMap;
  if (!colors || !fits(gif->SWidth, gif->SHeight))
    return std::nullopt;
  GraphicsControlBlock control{};
  control.TransparentColor = NO_TRANSPARENT_COLOR;
  DGifSavedExtensionToGCB(gif.get(), 0, &control);
  Image image{gif->SWidth, gif->SHeight, {}};
  image.rgba.assign(std::size_t(image.width) * image.height * 4, 0);
  const auto &desc = frame.ImageDesc;
  for (int y = 0; y < desc.Height; ++y)
    for (int x = 0; x < desc.Width; ++x) {
      const int targetX = desc.Left + x;
      const int targetY = desc.Top + y;
      const int index = frame.RasterBits[std::size_t(y) * desc.Width + x];
      if (targetX >= image.width || targetY >= image.height ||
          index == control.TransparentColor || index >= colors->ColorCount)
        continue;
      auto *pixel =
          &image.rgba[(std::size_t(targetY) * image.width + targetX) * 4];
      pixel[0] = colors->Colors[index].Red;
      pixel[1] = colors->Colors[index].Green;
      pixel[2] = colors->Colors[index].Blue;
      pixel[3] = 255;
    }
  return image;
}

// Uncompressed and bit-field BMPs, the kinds image programs write.
std::optional<Image> readBmp(const std::string &data) {
  const auto le = [&data](std::size_t at, int bytes) {
    std::uint32_t value = 0;
    for (int i = bytes - 1; i >= 0; --i)
      value = value << 8 | static_cast<std::uint8_t>(data[at + i]);
    return value;
  };
  if (data.size() < 26)
    return std::nullopt;
  const std::uint32_t offset = le(10, 4);
  const std::uint32_t header = le(14, 4);
  const bool core = header == 12;
  if (!core && (header < 40 || data.size() < 14 + header))
    return std::nullopt;
  const int width = int(core ? le(18, 2) : le(18, 4));
  const auto rawHeight =
      static_cast<std::int32_t>(core ? le(20, 2) : le(22, 4));
  const int height = rawHeight < 0 ? -rawHeight : rawHeight;
  const int bits = int(core ? le(24, 2) : le(28, 2));
  const std::uint32_t compression = core ? 0 : le(30, 4);
  if (!fits(width, height) || (compression != 0 && compression != 3))
    return std::nullopt;
  std::array<std::uint32_t, 4> masks{0xff0000, 0xff00, 0xff, 0};
  // Bit fields follow a 40-byte header and sit inside longer ones.
  if (compression == 3) {
    if (data.size() < 70)
      return std::nullopt;
    masks = {le(54, 4), le(58, 4), le(62, 4), header >= 56 ? le(66, 4) : 0};
  }
  const std::size_t paletteAt = 14 + header;
  const std::size_t paletteEntry = core ? 3 : 4;
  const std::size_t stride = ((std::size_t(width) * bits + 31) / 32) * 4;
  if (bits != 1 && bits != 4 && bits != 8 && bits != 24 && bits != 32)
    return std::nullopt;
  if (offset > data.size() || stride * height > data.size() - offset)
    return std::nullopt;
  const auto channel = [](std::uint32_t value, std::uint32_t mask) {
    if (!mask)
      return 255u;
    int shift = 0;
    while (!(mask >> shift & 1))
      ++shift;
    const std::uint32_t maximum = mask >> shift;
    return ((value & mask) >> shift) * 255u / maximum;
  };
  Image image{width, height, {}};
  image.rgba.resize(std::size_t(width) * height * 4);
  for (int y = 0; y < height; ++y) {
    const std::size_t row =
        offset + stride * std::size_t(rawHeight < 0 ? y : height - 1 - y);
    for (int x = 0; x < width; ++x) {
      auto *pixel = &image.rgba[(std::size_t(y) * width + x) * 4];
      if (bits <= 8) {
        const std::size_t bit = std::size_t(x) * bits;
        const unsigned index = static_cast<std::uint8_t>(data[row + bit / 8]) >>
                                   (8 - bits - bit % 8) &
                               ((1u << bits) - 1);
        const std::size_t entry = paletteAt + index * paletteEntry;
        if (entry + 3 > offset)
          return std::nullopt;
        pixel[0] = static_cast<std::uint8_t>(data[entry + 2]);
        pixel[1] = static_cast<std::uint8_t>(data[entry + 1]);
        pixel[2] = static_cast<std::uint8_t>(data[entry]);
        pixel[3] = 255;
      } else if (bits == 24) {
        const std::size_t at = row + std::size_t(x) * 3;
        pixel[0] = static_cast<std::uint8_t>(data[at + 2]);
        pixel[1] = static_cast<std::uint8_t>(data[at + 1]);
        pixel[2] = static_cast<std::uint8_t>(data[at]);
        pixel[3] = 255;
      } else {
        const std::uint32_t value = le(row + std::size_t(x) * 4, 4);
        for (int c = 0; c < 4; ++c)
          pixel[c] = static_cast<std::uint8_t>(channel(value, masks[c]));
      }
    }
  }
  return image;
}

} // namespace

std::optional<Image> readImage(const std::filesystem::path &path, int maxSide) {
  const auto data = readFile(path, kMaximumFileBytes);
  if (!data || data->size() < 12)
    return std::nullopt;
  const std::string_view head(*data);
  std::optional<Image> image;
  if (head.starts_with("\x89PNG\r\n\x1a\n"))
    image = readPng(*data);
  else if (head.starts_with("\xff\xd8"))
    image = readJpeg(*data, maxSide);
  else if (head.starts_with("RIFF") && head.substr(8, 4) == "WEBP")
    image = readWebp(*data, maxSide);
  else if (head.starts_with("GIF8"))
    image = readGif(path);
  else if (head.starts_with("BM"))
    image = readBmp(*data);
  if (!image || image->width <= 0 || image->height <= 0)
    return std::nullopt;
  return sampled(std::move(*image), maxSide);
}

bool writePng(const std::filesystem::path &path, int width, int height,
              const std::uint8_t *rgba) {
  png_image png{};
  png.version = PNG_IMAGE_VERSION;
  png.width = static_cast<png_uint_32>(width);
  png.height = static_cast<png_uint_32>(height);
  png.format = PNG_FORMAT_RGBA;
  return png_image_write_to_file(&png, path.c_str(), 0, rgba, 0, nullptr) != 0;
}

} // namespace LunaDash
