#pragma once

#include "compositor/display/DesktopScene.hpp"
#include "compositor/display/MainLoop.hpp"
#include "core/geometry/Geometry.hpp"

#include <krakenwx/anim/Animator.hpp>
#include <krakenwx/core/UniqueFd.hpp>
#include <krakenwx/gfx/Swapchain.hpp>
#include <krakenwx/scene/Graphics.hpp>
#include <krakenwx/scene/Scene.hpp>
#include <krakenwx/x11/connection/Connection.hpp>
#include <krakenwx/x11/input/Input.hpp>
#include <krakenwx/x11/output/Output.hpp>
#include <krakenwx/x11/wm/WindowManager.hpp>

#include <memory>
#include <string>
#include <vector>

namespace LunaDash {

// LunaDash's X11 session on KrakenWX: the compositing window manager of an
// X display. Windows are drawn through the scene, in the same layers as the
// Wayland session, onto Composite's overlay window, one frame of the whole
// screen at a time.
class X11Compositor {
public:
  struct Options {
    // The X display; empty takes DISPLAY.
    std::string display;
    // auto, opengl, gles, vulkan or software.
    std::string graphics = "auto";
  };

  // nullptr, with `error` set, when the display cannot be opened, another
  // window manager runs, or the renderer cannot start.
  static std::unique_ptr<X11Compositor> create(const Options &options,
                                               std::string *error);
  // Over a socket already connected to the X server.
  static std::unique_ptr<X11Compositor>
  create(kwx::UniqueFd socket, const Options &options, std::string *error);
  ~X11Compositor();
  X11Compositor(const X11Compositor &) = delete;
  X11Compositor &operator=(const X11Compositor &) = delete;

  MainLoop &mainLoop() { return *loop_; }
  kwx::EventLoop &loop() { return loop_->loop(); }
  kwx::x11::Connection &connection() { return *connection_; }
  kwx::x11::WindowManager &windowManager() { return *wm_; }
  kwx::x11::Output &output() { return *output_; }
  kwx::x11::Input &input() { return *input_; }
  kwx::scene::Graphics &graphics() { return *graphics_; }
  kwx::scene::Scene &scene() { return scene_; }
  SceneLayers &layers() { return layers_; }
  // The whole screen, as the overlay shows it.
  kwx::scene::Output &sceneOutput() { return shown_; }

  // The screen, in root coordinates.
  Rect layoutBox() const;
  // RandR's monitors, the primary first; the whole screen without any.
  std::vector<Rect> monitors() const;

  // Asks for a frame although nothing changed: an animation that steps on
  // beforePaint wants the next one.
  void scheduleFrame() { output_->requestFrame(); }

  // Warms the screen's colours to `kelvin`, 2500 to 6500 (neutral); false
  // out of that range.
  bool setNightTemperature(int kelvin);
  int nightTemperature() const { return nightTemperature_; }

  // The screen size or the monitors changed.
  kwx::Signal<> layoutChanged;
  // Before each frame is painted: animations step to `time`.
  kwx::Signal<kwx::anim::Time> beforePaint;

private:
  X11Compositor(std::unique_ptr<MainLoop> loop) : loop_(std::move(loop)) {}
  bool init(std::unique_ptr<kwx::x11::Connection> connection,
            const Options &options, std::string *error);
  void arrange();
  void paint();

  std::unique_ptr<MainLoop> loop_;
  std::unique_ptr<kwx::x11::Connection> connection_;
  std::unique_ptr<kwx::x11::WindowManager> wm_;
  std::unique_ptr<kwx::x11::Output> output_;
  std::unique_ptr<kwx::x11::Input> input_;
  std::unique_ptr<kwx::scene::Graphics> graphics_;
  kwx::scene::Scene scene_;
  SceneLayers layers_{scene_.root()};
  kwx::scene::RectNode background_{layers_.background, 1, 1,
                                   kDesktopBackground};
  kwx::scene::Output shown_{scene_};
  std::unique_ptr<kwx::gfx::Swapchain> swapchain_;
  int nightTemperature_ = kNeutralTemperature;
  kwx::Signal<>::Connection frameNeeded_;
  kwx::Signal<>::Connection frame_;
  kwx::Signal<>::Connection changed_;
};

} // namespace LunaDash
