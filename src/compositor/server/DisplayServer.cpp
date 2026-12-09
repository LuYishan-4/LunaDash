#include "compositor/server/DisplayServer.hpp"

#include "config/desktop/DesktopPreferences.hpp"
#include "core/filesystem/FileIo.hpp"
#include "core/log/Log.hpp"
#include "core/log/StallTrace.hpp"

#include "krakenwx/wayland/platform/drm/Drm.hpp"
#include "krakenwx/wayland/platform/headless/Headless.hpp"
#include "krakenwx/wayland/platform/wayland/WaylandPlatform.hpp"
#include "krakenwx/wayland/platform/x11/X11Platform.hpp"
#include "krakenwx/wayland/session/Session.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <drm_fourcc.h>
#include <glib.h>
#include <poll.h>
#include <wayland-server-core.h>

namespace LunaDash {
namespace {

using kwx::wayland::SceneOutput;

constexpr int kDefaultRefreshMilliHz = 60000;
// The colour shown where nothing is (premultiplied sRGB).
constexpr kwx::render::Color kBackground{0.043f, 0.067f, 0.078f, 1.0f};

// Colour gains of a black body at `kelvin` relative to 6500 K (Tanner
// Helland's fit), applied to linear light.
std::optional<kwx::render::Encoding> nightLightEncoding(int kelvin) {
  if (kelvin >= DisplayServer::kNeutralTemperature)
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
  return config;
}

std::unique_ptr<DisplayServer> DisplayServer::create(const Options &options,
                                                     std::string *error) {
  auto loop = kwx::EventLoop::create();
  if (!loop) {
    fail(error, "Could not create the event loop.");
    return nullptr;
  }
  std::unique_ptr<DisplayServer> server(
      new DisplayServer(options, std::move(loop)));
  if (!server->init(error))
    return nullptr;
  return server;
}

DisplayServer::DisplayServer(const Options &options,
                             std::unique_ptr<kwx::EventLoop> loop)
    : options_(options), loop_(std::move(loop)), layers_(scene_.root()),
      background_(layers_.background, 1, 1, kBackground),
      fullscreenBackdrop_(layers_.fullscreen, 1, 1, {0, 0, 0, 1}) {
  fullscreenBackdrop_.setEnabled(false);
}

DisplayServer::~DisplayServer() {
  callbacks_.clear();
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
  display_ = kwx::wayland::Display::create(*loop_);
  if (!display_)
    return fail(error, "Could not create the Wayland display.");
  if (!openDisplays(error))
    return false;

  const std::string &graphics = options_.graphics;
  if (graphics != "auto" && graphics != "opengl" && graphics != "gles" &&
      graphics != "vulkan")
    return fail(error, "Unknown graphics API: " + graphics);
  using Api = kwx::scene::Graphics::Api;
  const Api api = graphics == "vulkan" ? Api::Vulkan : Api::Gles;
  graphics_ = kwx::scene::Graphics::create(device(), api);
  // Automatic selection takes Vulkan when OpenGL ES cannot start; an
  // explicit choice never turns into another.
  if (!graphics_ && graphics == "auto")
    graphics_ = kwx::scene::Graphics::create(device(), Api::Vulkan);
  if (!graphics_)
    return fail(error, graphics == "vulkan"
                           ? "Vulkan could not start; check the render node, "
                             "the Vulkan driver and its external-memory "
                             "support, or choose --graphics auto."
                           : "No renderer could start on the render node.");
  graphics_->setBackground(kBackground);
  logInfo("LunaDash renderer: %s on the %s platform",
          graphics_->api() == Api::Vulkan ? "vulkan" : "gles",
          platformName_.c_str());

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
    auto platform = kwx::wayland::headless::Platform::create(*loop_);
    if (!platform)
      return fail(error, "The headless platform found no render node.");
    auto *raw = platform.get();
    addInitialOutputs_ = [this, raw, width, height] {
      raw->addOutput({width, height, kDefaultRefreshMilliHz, true},
                     graphics_->renderFormats());
    };
    platform_ = std::move(platform);
  } else if (name == "wayland") {
    auto platform = kwx::wayland::nested::WaylandPlatform::create(*loop_);
    if (!platform)
      return fail(error, "Could not connect to the host Wayland compositor.");
    auto *raw = platform.get();
    addInitialOutputs_ = [this, raw, width, height] {
      raw->addOutput(width, height, options_.fullscreen);
    };
    nestedInput_ = &raw->input;
    platform_ = std::move(platform);
  } else if (name == "x11") {
    auto platform = kwx::wayland::nested::X11Platform::create(*loop_);
    if (!platform)
      return fail(error, "Could not connect to the host X server.");
    auto *raw = platform.get();
    addInitialOutputs_ = [this, raw, width, height] {
      raw->addOutput(width, height, options_.fullscreen);
    };
    nestedInput_ = &raw->input;
    platform_ = std::move(platform);
  } else if (name == "drm") {
    session_ = kwx::wayland::Session::create(*loop_);
    if (!session_)
      return fail(error, "Could not take the seat (logind, seatd or direct).");
    platform_ = kwx::wayland::drm::Platform::create(*loop_, *session_);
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
  if (kelvin < 2500 || kelvin > kNeutralTemperature)
    return false;
  if (kelvin == nightTemperature_)
    return true;
  nightTemperature_ = kelvin;
  for (const auto &output : outputs_)
    applyNightLight(*output);
  return true;
}

void DisplayServer::applyNightLight(Output &output) const {
  output.shown().sceneOutput().setEncoding(
      nightLightEncoding(nightTemperature_));
}

void DisplayServer::scheduleFrames() {
  for (const auto &output : outputs_)
    output->output().scheduleFrame();
}

int DisplayServer::run() {
  running_ = true;
  GMainContext *context = g_main_context_default();
  const bool ownsContext = g_main_context_acquire(context);
  std::vector<GPollFD> glibDescriptors(16);
  std::vector<pollfd> descriptors;
  while (running_) {
    if (!loop_->dispatch(0)) {
      logCritical("LunaDash event dispatch failed.");
      status_ = 2;
      break;
    }
    if (!running_)
      break;
    gint maxPriority = 0;
    gint timeout = -1;
    gint glibCount = 0;
    if (ownsContext) {
      g_main_context_prepare(context, &maxPriority);
      while ((glibCount = g_main_context_query(
                  context, maxPriority, &timeout, glibDescriptors.data(),
                  static_cast<gint>(glibDescriptors.size()))) >
             static_cast<gint>(glibDescriptors.size()))
        glibDescriptors.resize(static_cast<std::size_t>(glibCount));
    }
    // What the handlers queued for clients leaves before the loop sleeps.
    loop_->beforeWait.emit();
    descriptors.clear();
    descriptors.push_back({loop_->fd(), POLLIN, 0});
    for (gint index = 0; index < glibCount; ++index) {
      const GPollFD &glib = glibDescriptors[static_cast<std::size_t>(index)];
      descriptors.push_back({glib.fd, static_cast<short>(glib.events), 0});
    }
    int result;
    do {
      result = ::poll(descriptors.data(), descriptors.size(), timeout);
    } while (result < 0 && errno == EINTR);
    if (result < 0) {
      logCritical("LunaDash could not poll its event loop.");
      status_ = 2;
      break;
    }
    if (ownsContext) {
      for (gint index = 0; index < glibCount; ++index)
        glibDescriptors[static_cast<std::size_t>(index)].revents =
            static_cast<gushort>(
                descriptors[static_cast<std::size_t>(index) + 1].revents);
      if (g_main_context_check(context, maxPriority, glibDescriptors.data(),
                               glibCount)) {
        StallTrace::beginDispatch();
        g_main_context_dispatch(context);
        StallTrace::endDispatch("GLib");
      }
    }
  }
  if (ownsContext)
    g_main_context_release(context);
  return status_;
}

void DisplayServer::stop(int status) {
  status_ = status;
  running_ = false;
}

bool DisplayServer::schedule(int delayMilliseconds,
                             std::function<void()> callback) {
  if (!callback)
    return false;
  auto *slot = &callbacks_.emplace_back();
  auto timer = loop_->timer([this, slot, run = std::move(callback)] {
    // The timer goes before the callback runs: it may schedule more.
    auto keep = std::move(run);
    std::erase_if(callbacks_, [slot](const auto &t) { return &t == slot; });
    keep();
  });
  if (!timer) {
    callbacks_.pop_back();
    logCritical("Could not schedule a compositor event-loop callback.");
    return false;
  }
  timer->armAfter(std::chrono::milliseconds(std::max(1, delayMilliseconds)));
  *slot = std::move(timer);
  return true;
}

} // namespace LunaDash
