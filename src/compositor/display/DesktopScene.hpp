#pragma once

#include "krakenwx/render/Types.hpp"
#include "krakenwx/scene/Graphics.hpp"
#include "krakenwx/scene/Node.hpp"

#include <memory>
#include <optional>
#include <string>

namespace LunaDash {

// The colour shown where nothing is (premultiplied sRGB).
inline constexpr kwx::render::Color kDesktopBackground{0.043f, 0.067f, 0.078f,
                                                       1.0f};

// Night light runs from 2500 K (warmest) to 6500 K (neutral).
inline constexpr int kNightLightMinimum = 2500;
inline constexpr int kNeutralTemperature = 6500;

// The encoding that warms an output's colours to `kelvin`; nullopt when
// neutral.
std::optional<kwx::render::Encoding> nightLightEncoding(int kelvin);

// Whether `api` names a renderer: auto, opengl, gles, vulkan or software.
bool validGraphicsApi(const std::string &api);
// What `graphics` renders with: gles or vulkan.
const char *graphicsName(const kwx::scene::Graphics &graphics);
// The renderer named `api` (auto, opengl, gles, vulkan or software) on
// `device`, clearing to the desktop background; nullptr, with `error` set,
// when it cannot start. Automatic selection takes Vulkan when OpenGL ES
// cannot start, and OpenGL ES on the CPU (Mesa's llvmpipe) when neither can;
// an explicit choice never turns into another.
std::unique_ptr<kwx::scene::Graphics>
createDesktopGraphics(kwx::gfx::Device &device, const std::string &api,
                      std::string *error);

// The scene's layers, bottom to top, in either session.
struct SceneLayers {
  explicit SceneLayers(kwx::scene::Tree &root)
      : background(root), bottom(root), normal(root), animation(root),
        overview(root), top(root), fullscreen(root), overlay(root),
        splash(root), lock(root) {}
  kwx::scene::Tree background;
  kwx::scene::Tree bottom;
  kwx::scene::Tree normal;
  kwx::scene::Tree animation;
  // Window previews of the workspace overview, below the shell's panels.
  kwx::scene::Tree overview;
  kwx::scene::Tree top;
  kwx::scene::Tree fullscreen;
  kwx::scene::Tree overlay;
  // The session splash, above everything while the shell starts.
  kwx::scene::Tree splash;
  // The lock screen, above everything while the session is locked.
  kwx::scene::Tree lock;
};

} // namespace LunaDash
