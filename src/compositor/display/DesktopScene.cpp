#include "compositor/display/DesktopScene.hpp"

#include "core/log/Log.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>

namespace LunaDash {
namespace {

// Mesa's software rasterizer for what is created while this lives. The
// variable is put back afterwards, so applications started later keep their
// GPU.
class SoftwareRendering {
public:
  SoftwareRendering() {
    if (const char *value = std::getenv(kVariable))
      previous_ = value;
    setenv(kVariable, "1", 1);
  }
  ~SoftwareRendering() {
    if (previous_)
      setenv(kVariable, previous_->c_str(), 1);
    else
      unsetenv(kVariable);
  }
  SoftwareRendering(const SoftwareRendering &) = delete;
  SoftwareRendering &operator=(const SoftwareRendering &) = delete;

private:
  static constexpr const char *kVariable = "LIBGL_ALWAYS_SOFTWARE";
  std::optional<std::string> previous_;
};

} // namespace

// Colour gains of a black body at `kelvin` relative to 6500 K (Tanner
// Helland's fit), applied to linear light.
std::optional<kwx::render::Encoding> nightLightEncoding(int kelvin) {
  if (kelvin >= kNeutralTemperature)
    return std::nullopt;
  const double temperature = kelvin / 100.0;
  const auto gain = [](double value) {
    return static_cast<float>(std::clamp(value / 255.0, 0.0, 1.0));
  };
  kwx::render::Encoding encoding;
  encoding.matrix = kwx::Mat3::scale(
      1, gain(99.4708025861 * std::log(temperature) - 161.1195681661));
  encoding.matrix.m[8] =
      gain(138.5177312231 * std::log(temperature - 10.0) - 305.0447927307);
  return encoding;
}

std::unique_ptr<kwx::scene::Graphics>
createDesktopGraphics(kwx::gfx::Device &device, const std::string &api,
                      std::string *error) {
  if (!validGraphicsApi(api)) {
    *error = "Unknown graphics API: " + api;
    return nullptr;
  }
  using Api = kwx::scene::Graphics::Api;
  std::unique_ptr<kwx::scene::Graphics> graphics;
  if (api == "software") {
    const SoftwareRendering software;
    graphics = kwx::scene::Graphics::create(device, Api::Gles);
  } else {
    graphics = kwx::scene::Graphics::create(
        device, api == "vulkan" ? Api::Vulkan : Api::Gles);
  }
  if (!graphics && api == "auto")
    graphics = kwx::scene::Graphics::create(device, Api::Vulkan);
  if (!graphics && api == "auto") {
    // No GPU driver works: draw on the CPU rather than not at all.
    logWarning("Neither OpenGL ES nor Vulkan started on the GPU; trying "
               "software rendering.");
    const SoftwareRendering software;
    graphics = kwx::scene::Graphics::create(device, Api::Gles);
  }
  if (!graphics) {
    *error = api == "vulkan"
                 ? "Vulkan could not start; check the render node, the Vulkan "
                   "driver and its external-memory support, or choose "
                   "--graphics auto."
             : api == "software"
                 ? "Software rendering could not start; check that Mesa's "
                   "llvmpipe is installed."
                 : "No renderer could start on the render node.";
    return nullptr;
  }
  graphics->setBackground(kDesktopBackground);
  logInfo("LunaDash renderer: %s", graphicsName(*graphics));
  return graphics;
}

bool validGraphicsApi(const std::string &api) {
  return api == "auto" || api == "opengl" || api == "gles" || api == "vulkan" ||
         api == "software";
}

const char *graphicsName(const kwx::scene::Graphics &graphics) {
  return graphics.api() == kwx::scene::Graphics::Api::Vulkan ? "vulkan"
                                                             : "gles";
}

} // namespace LunaDash
