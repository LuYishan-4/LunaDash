#include "compositor/server/DisplayServer.hpp"

#include "config/desktop/DesktopPreferences.hpp"
#include "core/filesystem/FileIo.hpp"
#include "core/log/Log.hpp"

#include "krakenwx/wayland/platform/drm/Drm.hpp"
#include "krakenwx/wayland/platform/headless/Headless.hpp"
#include "krakenwx/wayland/platform/wayland/WaylandPlatform.hpp"
#include "krakenwx/wayland/platform/x11/X11Platform.hpp"
#include "krakenwx/wayland/session/Session.hpp"

#include <algorithm>
#include <cmath>
#include <drm_fourcc.h>
#include <wayland-server-core.h>

namespace LunaDash {
namespace {

using kwx::wayland::SceneOutput;

constexpr int kDefaultRefreshMilliHz = 60000;
bool fail(std::string *error, std::string message) {
  if (error)
    *error = std::move(message);
  return false;
}

} // namespace

DisplayServer::Output::Output(DisplayServer &server,
                              kwx::wayland::Output &output)
    : server_(server),
      shown_(output, server.scene_, *server.graphics_, server.device()) {
  beforePaint_ = shown_.beforePaint.connect(
      [this](kwx::anim::Time when) { server_.beforePaint.emit(*this, when); });
  needsConfiguration_ = output.needsConfiguration.connect([this] {
    // A nested window was resized, or a display came back with new modes.
    auto config = shown_.config();
    const auto &modes = shown_.output().modes();
    const auto preferred = std::ranges::find_if(
        modes, [](const kwx::wayland::Mode &mode) { return mode.preferred; });
    if (preferred != modes.end())
      config.mode = *preferred;
    else if (!modes.empty())
      config.mode = modes.front();
    configure(config);
  });
  presented_ = output.presented.connect(
      [this](const kwx::wayland::Presentation &presentation) {
        if (global_)
          server_.presentationTime_->presented(*global_, presentation);
      });
  destroying_ =
      output.destroying.connect([this] { server_.removeOutput(*this); });
}

Rect DisplayServer::Output::area() const {
  if (!shown_.config().enabled)
    return {};
  const auto box = shown_.sceneOutput().layoutBox();
  const auto round = [](float value) {
    return static_cast<int>(std::lround(value));
  };
  return Rect(round(box.x), round(box.y), round(box.width), round(box.height));
}

bool DisplayServer::Output::configure(const SceneOutput::Config &config) {
  if (!shown_.configure(config))
    return false;
  server_.arrange();
  return true;
}

void DisplayServer::Output::announce() {
  const auto &config = shown_.config();
  if (!config.enabled) {
    global_.reset();
    return;
  }
  const kwx::wayland::Output &output = shown_.output();
  const Rect place = area();
  kwx::wayland::OutputInfo info{
      .name = output.name(),
      .description = output.description(),
      .make = output.make(),
      .model = output.model(),
      .physicalWidth = output.physicalWidth(),
      .physicalHeight = output.physicalHeight(),
      .mode = config.mode,
      .x = place.x(),
      .y = place.y(),
      .logicalWidth = place.width(),
      .logicalHeight = place.height(),
      .scale = config.scale,
      .transform = config.transform,
  };
  if (global_)
    global_->update(std::move(info));
  else if ((global_ = kwx::wayland::OutputGlobal::create(*server_.display_,
                                                         std::move(info))))
    // Surfaces shown on it are told so.
    global_->setSceneOutput(&shown_.sceneOutput());
}

SceneOutput::Config DisplayServer::Output::initialConfig() const {
  const kwx::wayland::Output &output = shown_.output();
  SceneOutput::Config config;
  std::string settingsError;
  const auto settings = loadDisplayConfiguration(output.name(), &settingsError);
  if (!settingsError.empty())
    logWarning("Could not read the saved settings of %s: %s",
               output.name().c_str(), settingsError.c_str());
  const auto &modes = output.modes();
  const auto preferred = std::ranges::find_if(
      modes, [](const kwx::wayland::Mode &mode) { return mode.preferred; });
  if (preferred != modes.end()) {
    config.mode = *preferred;
    // The fastest refresh at the preferred size.
    for (const auto &mode : modes)
      if (mode.width == preferred->width && mode.height == preferred->height &&
          mode.refresh > config.mode.refresh)
        config.mode = mode;
  } else if (!modes.empty()) {
    config.mode = modes.front();
  } else {
    config.mode = {server_.options_.outputSize.width(),
                   server_.options_.outputSize.height(),
                   kDefaultRefreshMilliHz};
  }
  if (!server_.nested_) {
    const int width = settings.value("width", 0);
    const int height = settings.value("height", 0);
    const int refresh = settings.value("refresh", 0);
    const auto saved =
        std::ranges::find_if(modes, [&](const kwx::wayland::Mode &mode) {
          return mode.width == width && mode.height == height &&
                 mode.refresh == refresh;
        });
    if (saved != modes.end())
      config.mode = *saved;
  }
  config.scale =
      std::clamp(static_cast<float>(settings.value("scale", 1.0)), 1.0f, 3.0f);
  return server_.withPresentation(*this, config);
}

std::unique_ptr<DisplayServer> DisplayServer::create(MainLoop &loop,
                                                     const Options &options,
                                                     std::string *error) {
  std::unique_ptr<DisplayServer> server(new DisplayServer(options, loop));
  if (!server->init(error))
    return nullptr;
  return server;
}

DisplayServer::DisplayServer(const Options &options, MainLoop &loop)
    : options_(options), loop_(loop), layers_(scene_.root()),
      background_(layers_.background, 1, 1, kDesktopBackground),
      fullscreenBackdrop_(layers_.fullscreen, 1, 1, {0, 0, 0, 1}),
      // Outputs start as the preferences say, before the compositor applies them.
      presentation_(LunaDash::presentationPreferences(desktopPreferences())) {
  fullscreenBackdrop_.setEnabled(false);
}

DisplayServer::~DisplayServer() {
  newOutput_.disconnect();
  // Clients first: their surfaces hold buffers the renderer imported.
  if (display_)
    wl_display_destroy_clients(display_->native());
  outputs_.clear();
}

kwx::gfx::Device &DisplayServer::device() { return platform_->device(); }

bool DisplayServer::createSurfaceProtocols() {
  using namespace kwx::wayland;
  SurfaceProtocols &p = surfaceProtocols_;
  p.viewporter = Viewporter::create(*display_);
  p.singlePixelBuffer = SinglePixelBuffer::create(*display_);
  p.fractionalScale = FractionalScaleManager::create(*display_);
  p.linuxDmabuf = LinuxDmabuf::create(
      *display_, device().id(), graphics_->textureFormats(),
      [this](const std::shared_ptr<kwx::gfx::Buffer> &buffer) {
        return graphics_->canSample(buffer);
      });
  // Explicit sync needs the device's sync timelines.
  if (device().timelines())
    p.drmSyncobj = DrmSyncobjManager::create(*display_, device().fd());
  p.fifo = FifoManager::create(*display_);
  p.commitTiming = CommitTimingManager::create(*display_);
  p.alphaModifier = AlphaModifier::create(*display_);
  p.tearingControl = TearingControlManager::create(*display_);
  p.contentType = ContentTypeManager::create(*display_);
  p.securityContext = SecurityContextManager::create(*display_);
  return p.viewporter && p.singlePixelBuffer && p.fractionalScale &&
         p.linuxDmabuf && (p.drmSyncobj || !device().timelines()) && p.fifo &&
         p.commitTiming && p.alphaModifier && p.tearingControl &&
         p.contentType && p.securityContext;
}

bool DisplayServer::init(std::string *error) {
  display_ = kwx::wayland::Display::create(loop());
  if (!display_)
    return fail(error, "Could not create the Wayland display.");
  if (!openDisplays(error))
    return false;

  std::string reason;
  graphics_ = createDesktopGraphics(device(), options_.graphics, &reason);
  if (!graphics_)
    return fail(error, reason);
  logInfo("LunaDash platform: %s", platformName_.c_str());

  compositor_ = kwx::wayland::Compositor::create(
      *display_, {DRM_FORMAT_ARGB8888, DRM_FORMAT_XRGB8888, DRM_FORMAT_ABGR8888,
                  DRM_FORMAT_XBGR8888});
  if (!compositor_)
    return fail(error, "Could not create the wl_compositor global.");
  presentationTime_ = kwx::wayland::PresentationTime::create(*display_);
  xdgOutputManager_ = kwx::wayland::XdgOutputManager::create(*display_);
  if (!presentationTime_ || !xdgOutputManager_)
    return fail(error, "Could not create the output globals.");
  xdgShell_ = kwx::wayland::XdgShell::create(*display_);
  if (!xdgShell_)
    return fail(error, "Could not create the xdg-shell global.");
  if (!createSurfaceProtocols())
    return fail(error, "Could not create the surface protocol globals.");

  newOutput_ = platform_->newOutput.connect(
      [this](kwx::wayland::Output &output) { addOutput(output); });
  updateBackground();
  return true;
}

bool DisplayServer::openDisplays(std::string *error) {
  std::string name = options_.platform;
  if (name == "auto")
    name = !environmentValue("WAYLAND_DISPLAY").empty() ? "wayland"
           : !environmentValue("DISPLAY").empty()       ? "x11"
                                                        : "drm";
  platformName_ = name;
  nested_ = name == "wayland" || name == "x11";
  const int width = options_.outputSize.width();
  const int height = options_.outputSize.height();
  if (name == "headless") {
    auto platform = kwx::wayland::headless::Platform::create(loop());
    if (!platform)
      return fail(error, "The headless platform found no render node.");
    auto *raw = platform.get();
    addInitialOutputs_ = [this, raw, width, height] {
      raw->addOutput({width, height, kDefaultRefreshMilliHz, true},
                     graphics_->renderFormats());
    };
    platform_ = std::move(platform);
  } else if (name == "wayland") {
    auto platform = kwx::wayland::nested::WaylandPlatform::create(loop());
    if (!platform)
      return fail(error, "Could not connect to the host Wayland compositor.");
    auto *raw = platform.get();
    addInitialOutputs_ = [this, raw, width, height] {
      raw->addOutput(width, height, options_.fullscreen);
    };
    nestedInput_ = &raw->input;
    platform_ = std::move(platform);
  } else if (name == "x11") {
    auto platform = kwx::wayland::nested::X11Platform::create(loop());
    if (!platform)
      return fail(error, "Could not connect to the host X server.");
    auto *raw = platform.get();
    addInitialOutputs_ = [this, raw, width, height] {
      raw->addOutput(width, height, options_.fullscreen);
    };
    nestedInput_ = &raw->input;
    platform_ = std::move(platform);
  } else if (name == "drm") {
    session_ = kwx::wayland::Session::create(loop());
    if (!session_)
      return fail(error, "Could not take the seat (logind, seatd or direct).");
    platform_ = kwx::wayland::drm::Platform::create(loop(), *session_);
    if (!platform_)
      return fail(error, "No GPU with a display could be opened.");
  } else {
    return fail(error, "Unknown platform: " + name);
  }
  return true;
}

bool DisplayServer::start(const std::string &socket, std::string *error) {
  if (!display_->addSocket(socket))
    return fail(error, "Could not open the Wayland socket " + socket + ".");
  if (!nested_ && platformName_ != "headless" && socket != "wayland-0") {
    if (display_->addSocket("wayland-0"))
      logInfo("LunaDash Wayland compatibility socket: wayland-0");
    else
      logWarning("LunaDash could not open the wayland-0 compatibility socket; "
                 "helpers that hard-code wayland-0 may not work.");
  }
  if (addInitialOutputs_)
    std::exchange(addInitialOutputs_, {})();
  if (!platform_->start())
    return fail(error, "The " + platformName_ + " platform could not start.");
  return true;
}

void DisplayServer::addOutput(kwx::wayland::Output &output) {
  auto added = std::make_unique<Output>(*this, output);
  Output &shown = *added;
  outputs_.push_back(std::move(added));
  applyNightLight(shown);
  if (!shown.configure(shown.initialConfig())) {
    // The saved mode or scale may no longer fit: try the plain preferred one.
    auto fallback = shown.initialConfig();
    fallback.scale = 1;
    fallback.hdr.reset();
    const auto &modes = output.modes();
    const auto preferred = std::ranges::find_if(
        modes, [](const kwx::wayland::Mode &mode) { return mode.preferred; });
    if (preferred != modes.end())
      fallback.mode = *preferred;
    if (!shown.configure(fallback)) {
      logWarning("%s refused every configuration", output.name().c_str());
      std::erase_if(outputs_, [&](const auto &o) { return o.get() == &shown; });
      return;
    }
  }
  outputAdded.emit(shown);
}

void DisplayServer::removeOutput(Output &output) {
  const auto it = std::ranges::find_if(
      outputs_, [&](const auto &o) { return o.get() == &output; });
  if (it == outputs_.end())
    return;
  outputRemoved.emit(output);
  outputs_.erase(it);
  arrange();
}

void DisplayServer::arrange() {
  // Left to right, as they came.
  int x = 0;
  for (const auto &output : outputs_) {
    auto config = output->config();
    if (!config.enabled) {
      output->announce();
      continue;
    }
    if (config.x != x || config.y != 0) {
      config.x = x;
      config.y = 0;
      output->shown_.configure(config);
    }
    output->announce();
    x += output->area().width();
  }
  updateBackground();
  layoutChanged.emit();
}

DisplayServer::Output *
DisplayServer::outputFor(const kwx::wayland::Output &output) const {
  for (const auto &shown : outputs_)
    if (&shown->output() == &output)
      return shown.get();
  return nullptr;
}

Rect DisplayServer::layoutBox() const {
  Rect box;
  for (const auto &output : outputs_)
    if (!output->area().isEmpty())
      box = box.united(output->area());
  return box;
}

void DisplayServer::updateBackground() {
  Rect box = layoutBox();
  if (box.isEmpty())
    box = Rect(0, 0, options_.outputSize.width(), options_.outputSize.height());
  background_.setPosition(static_cast<float>(box.x()),
                          static_cast<float>(box.y()));
  background_.setSize(static_cast<float>(box.width()),
                      static_cast<float>(box.height()));
}

bool DisplayServer::setNightTemperature(int kelvin) {
  if (kelvin < kNightLightMinimum || kelvin > kNeutralTemperature)
    return false;
  if (kelvin == nightTemperature_)
    return true;
  nightTemperature_ = kelvin;
  for (const auto &output : outputs_)
    applyNightLight(*output);
  return true;
}

void DisplayServer::applyNightLight(Output &output) const {
  const auto encoding = nightLightEncoding(nightTemperature_);
  output.shown().setColorTransform(
      encoding ? std::optional(encoding->matrix) : std::nullopt);
}

SceneOutput::Config DisplayServer::withPresentation(const Output &output,
                                                    SceneOutput::Config config) const {
  const kwx::wayland::Output &device = output.output();
  config.directScanout = presentation_.directScanout;
  config.sdrWhite = static_cast<float>(presentation_.sdrWhite);
  // HDR on displays that report an HDR10 peak and take the metadata.
  if (presentation_.hdr && device.capabilities().hdr && device.maxLuminance() > 0)
    config.hdr = hdrMetadata(device.maxLuminance());
  else
    config.hdr.reset();
  return config;
}

void DisplayServer::setPresentationPreferences(
    const PresentationPreferences &preferences) {
  if (preferences == presentation_)
    return;
  presentation_ = preferences;
  for (const auto &output : outputs_) {
    if (!output->config().enabled)
      continue;
    auto next = withPresentation(*output, output->config());
    if (next == output->config())
      continue;
    if (output->configure(next))
      continue;
    if (next.hdr) {
      logWarning("%s could not switch to HDR; it stays SDR.",
                 output->output().name().c_str());
      next.hdr.reset();
      if (next == output->config() || output->configure(next))
        continue;
    }
    logWarning("%s refused the new presentation settings.",
               output->output().name().c_str());
  }
}

void DisplayServer::present(Output &output,
                            const kwx::wayland::SurfaceState *fullscreen) {
  const PresentationChoice choice = choosePresentation(presentation_, fullscreen);
  output.shown().setPresentation(choice.mode, choice.type);
}

void DisplayServer::scheduleFrames() {
  for (const auto &output : outputs_)
    output->output().scheduleFrame();
}

} // namespace LunaDash
