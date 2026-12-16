#pragma once

#include "compositor/display/DesktopScene.hpp"
#include "compositor/display/MainLoop.hpp"
#include "core/geometry/Geometry.hpp"

#include <krakenwx/core/EventLoop.hpp>
#include <krakenwx/scene/Graphics.hpp>
#include <krakenwx/scene/Scene.hpp>
#include "compositor/server/Presentation.hpp"
#include <krakenwx/wayland/output/SceneOutput.hpp>
#include <krakenwx/wayland/platform/NestedInput.hpp>
#include <krakenwx/wayland/platform/Platform.hpp>
#include <krakenwx/wayland/server/Display.hpp>
#include <krakenwx/wayland/server/OutputGlobal.hpp>
#include <krakenwx/wayland/server/Surface.hpp>
#include <krakenwx/wayland/server/XdgShell.hpp>
#include <krakenwx/wayland/server/protocols/FractionalScale.hpp>
#include <krakenwx/wayland/server/protocols/LinuxDmabuf.hpp>
#include <krakenwx/wayland/server/protocols/PresentationTime.hpp>
#include <krakenwx/wayland/server/protocols/SecurityContext.hpp>
#include <krakenwx/wayland/server/protocols/SinglePixelBuffer.hpp>
#include <krakenwx/wayland/server/protocols/SurfaceHints.hpp>
#include <krakenwx/wayland/server/protocols/SurfaceSync.hpp>
#include <krakenwx/wayland/server/protocols/Viewporter.hpp>
#include <krakenwx/wayland/server/protocols/XdgOutput.hpp>
#include <krakenwx/wayland/session/Session.hpp>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace LunaDash {

// LunaDash's display server on KrakenWX: the event loop (with GLib's), the
// Wayland display, where outputs come from, the renderer, and the scene in
// LunaDash's layers, shown on every output.
class DisplayServer {
public:
  struct Options {
    // auto (nested when WAYLAND_DISPLAY or DISPLAY is set, else DRM), drm,
    // wayland, x11 or headless.
    std::string platform = "auto";
    // auto, opengl, gles or vulkan.
    std::string graphics = "auto";
    // Windowed nested outputs and headless outputs are this big.
    Size outputSize{1280, 720};
    // A nested session fills its host's screen.
    bool fullscreen = false;
  };

  // An output and what it shows of the scene.
  class Output {
  public:
    Output(DisplayServer &server, kwx::wayland::Output &output);
    Output(const Output &) = delete;
    Output &operator=(const Output &) = delete;

    kwx::wayland::Output &output() const { return shown_.output(); }
    kwx::wayland::SceneOutput &shown() { return shown_; }
    const kwx::wayland::SceneOutput &shown() const { return shown_; }
    // What clients see of it; null while it is off.
    kwx::wayland::OutputGlobal *global() const { return global_.get(); }
    const kwx::wayland::SceneOutput::Config &config() const {
      return shown_.config();
    }
    // Its area in layout coordinates; empty while it is off.
    Rect area() const;
    // Applies `config`; false when the output refuses it.
    bool configure(const kwx::wayland::SceneOutput::Config &config);

  private:
    friend DisplayServer;
    // The mode it starts with: saved, else its best at its preferred size,
    // else the server's output size.
    kwx::wayland::SceneOutput::Config initialConfig() const;
    // Tells clients its current mode, scale and place.
    void announce();

    DisplayServer &server_;
    kwx::wayland::SceneOutput shown_;
    std::unique_ptr<kwx::wayland::OutputGlobal> global_;
    kwx::Signal<const kwx::wayland::Presentation &>::Connection presented_;
    kwx::Signal<kwx::anim::Time>::Connection beforePaint_;
    kwx::Signal<>::Connection needsConfiguration_;
    kwx::Signal<>::Connection destroying_;
  };

  // On `loop`, which outlives it; nullptr, with `error` set, when the
  // platform or the renderer could not start.
  static std::unique_ptr<DisplayServer> create(MainLoop &loop,
                                               const Options &options,
                                               std::string *error);
  ~DisplayServer();
  DisplayServer(const DisplayServer &) = delete;
  DisplayServer &operator=(const DisplayServer &) = delete;

  kwx::EventLoop &loop() { return loop_.loop(); }
  kwx::wayland::Display &display() { return *display_; }
  kwx::wayland::Platform &platform() { return *platform_; }
  kwx::gfx::Device &device();
  kwx::scene::Graphics &graphics() { return *graphics_; }
  kwx::wayland::Compositor &compositor() { return *compositor_; }
  kwx::wayland::PresentationTime &presentationTime() {
    return *presentationTime_;
  }
  // Windows and popups: windows are the compositor's, popups go with what
  // they pop up from.
  kwx::wayland::XdgShell &xdgShell() { return *xdgShell_; }
  kwx::scene::Scene &scene() { return scene_; }
  SceneLayers &layers() { return layers_; }
  // Black under a fullscreen window that does not fill the screen.
  kwx::scene::RectNode &fullscreenBackdrop() { return fullscreenBackdrop_; }
  // The desktop colour at the bottom of the background layer.
  kwx::scene::RectNode &background() { return background_; }
  // True when another Wayland or X11 display hosts this one.
  bool nested() const { return nested_; }
  // A nested session filling its host's screen.
  bool fullscreen() const { return options_.fullscreen; }
  const std::string &platformName() const { return platformName_; }
  // The seat taken on real hardware; nullptr when nested or headless.
  kwx::wayland::Session *session() const { return session_.get(); }
  // The host's input when nested; nullptr otherwise.
  kwx::wayland::NestedInput *nestedInput() const { return nestedInput_; }
  // The output showing `output`; nullptr when it shows none.
  Output *outputFor(const kwx::wayland::Output &output) const;

  // In the order they came; the first is the primary output.
  const std::vector<std::unique_ptr<Output>> &outputs() const {
    return outputs_;
  }
  Output *primaryOutput() const {
    return outputs_.empty() ? nullptr : outputs_.front().get();
  }
  // What all outputs cover, in layout coordinates.
  Rect layoutBox() const;
  // Asks every output for a frame.
  void scheduleFrames();
  // Warms every output's colours to `kelvin`, 2500 to 6500 (neutral); false
  // out of that range.
  bool setNightTemperature(int kelvin);
  int nightTemperature() const { return nightTemperature_; }
  // How outputs present frames. Outputs whose HDR or direct scanout changes
  // are reconfigured; one that refuses HDR stays SDR.
  void setPresentationPreferences(const PresentationPreferences &preferences);
  const PresentationPreferences &presentationPreferences() const {
    return presentation_;
  }
  // Presents `output`'s next frames for `fullscreen`, the surface of the
  // window filling it, or null (see choosePresentation).
  void present(Output &output, const kwx::wayland::SurfaceState *fullscreen);

  // Opens the client sockets and starts announcing outputs. Clients connect
  // to `socket`; a session on real hardware also offers wayland-0.
  bool start(const std::string &socket, std::string *error);
  MainLoop &mainLoop() { return loop_; }

  kwx::Signal<Output &> outputAdded;
  kwx::Signal<Output &> outputRemoved;
  // An output's configuration or place changed.
  kwx::Signal<> layoutChanged;
  // Before each frame is painted on `output`, at when it is expected on
  // screen: animations step to it.
  kwx::Signal<Output &, kwx::anim::Time> beforePaint;

private:
  DisplayServer(const Options &options, MainLoop &loop);
  bool init(std::string *error);
  bool createSurfaceProtocols();
  bool openDisplays(std::string *error);
  void addOutput(kwx::wayland::Output &output);
  void removeOutput(Output &output);
  // Places the outputs, tells clients, and resizes the background.
  void arrange();
  void updateBackground();
  void applyNightLight(Output &output) const;
  // `config` with HDR and direct scanout as the preferences have them.
  kwx::wayland::SceneOutput::Config
  withPresentation(const Output &output,
                   kwx::wayland::SceneOutput::Config config) const;

  Options options_;
  MainLoop &loop_;
  std::unique_ptr<kwx::wayland::Display> display_;
  std::unique_ptr<kwx::wayland::Session> session_;
  std::unique_ptr<kwx::wayland::Platform> platform_;
  // Outputs a headless or nested platform gets once it is created.
  std::function<void()> addInitialOutputs_;
  std::unique_ptr<kwx::scene::Graphics> graphics_;
  std::unique_ptr<kwx::wayland::Compositor> compositor_;
  std::unique_ptr<kwx::wayland::PresentationTime> presentationTime_;
  std::unique_ptr<kwx::wayland::XdgOutputManager> xdgOutputManager_;
  std::unique_ptr<kwx::wayland::XdgShell> xdgShell_;
  // Globals that only extend surfaces: sizes, buffers, timing, hints.
  struct SurfaceProtocols {
    std::unique_ptr<kwx::wayland::Viewporter> viewporter;
    std::unique_ptr<kwx::wayland::SinglePixelBuffer> singlePixelBuffer;
    std::unique_ptr<kwx::wayland::FractionalScaleManager> fractionalScale;
    std::unique_ptr<kwx::wayland::LinuxDmabuf> linuxDmabuf;
    std::unique_ptr<kwx::wayland::DrmSyncobjManager> drmSyncobj;
    std::unique_ptr<kwx::wayland::FifoManager> fifo;
    std::unique_ptr<kwx::wayland::CommitTimingManager> commitTiming;
    std::unique_ptr<kwx::wayland::AlphaModifier> alphaModifier;
    std::unique_ptr<kwx::wayland::TearingControlManager> tearingControl;
    std::unique_ptr<kwx::wayland::ContentTypeManager> contentType;
    std::unique_ptr<kwx::wayland::SecurityContextManager> securityContext;
  } surfaceProtocols_;
  kwx::scene::Scene scene_;
  SceneLayers layers_;
  kwx::scene::RectNode background_;
  kwx::scene::RectNode fullscreenBackdrop_;
  std::vector<std::unique_ptr<Output>> outputs_;
  std::string platformName_;
  kwx::wayland::NestedInput *nestedInput_ = nullptr;
  bool nested_ = false;
  int nightTemperature_ = kNeutralTemperature;
  PresentationPreferences presentation_;
  kwx::Signal<kwx::wayland::Output &>::Connection newOutput_;
};

} // namespace LunaDash
