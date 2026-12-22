#include "compositor/xsession/X11Compositor.hpp"

#include "core/log/Log.hpp"

#include <drm_fourcc.h>

#include <algorithm>

namespace LunaDash {

namespace {

std::unique_ptr<X11Compositor> failed(std::string *error, std::string message) {
  *error = std::move(message);
  return nullptr;
}

} // namespace

std::unique_ptr<X11Compositor> X11Compositor::create(const Options &options,
                                                     std::string *error) {
  auto loop = MainLoop::create();
  if (!loop)
    return failed(error, "Could not create the event loop.");
  auto connection = kwx::x11::Connection::create(
      loop->loop(),
      options.display.empty() ? nullptr : options.display.c_str());
  if (!connection)
    return failed(error,
                  "Could not open the X display, or it lacks "
                  "Composite, Damage, DRI3, Present, RandR or XInput 2.");
  std::unique_ptr<X11Compositor> compositor(new X11Compositor(std::move(loop)));
  if (!compositor->init(std::move(connection), options, error))
    return nullptr;
  return compositor;
}

std::unique_ptr<X11Compositor> X11Compositor::create(kwx::UniqueFd socket,
                                                     const Options &options,
                                                     std::string *error) {
  auto loop = MainLoop::create();
  if (!loop)
    return failed(error, "Could not create the event loop.");
  auto connection =
      kwx::x11::Connection::create(loop->loop(), std::move(socket));
  if (!connection)
    return failed(error, "The X server lacks Composite, Damage, DRI3, "
                         "Present, RandR or XInput 2.");
  std::unique_ptr<X11Compositor> compositor(new X11Compositor(std::move(loop)));
  if (!compositor->init(std::move(connection), options, error))
    return nullptr;
  return compositor;
}

X11Compositor::~X11Compositor() = default;

bool X11Compositor::init(std::unique_ptr<kwx::x11::Connection> connection,
                         const Options &options, std::string *error) {
  connection_ = std::move(connection);
  wm_ = kwx::x11::WindowManager::create(*connection_);
  if (!wm_) {
    *error = "Another window manager or compositor runs on this display.";
    return false;
  }
  output_ = kwx::x11::Output::create(*connection_, *wm_);
  if (!output_) {
    *error = "Could not take the screen's overlay window.";
    return false;
  }
  input_ = kwx::x11::Input::create(*connection_);
  if (!input_) {
    *error = "Could not follow the X server's input.";
    return false;
  }
  graphics_ = createDesktopGraphics(output_->device(), options.graphics, error);
  if (!graphics_)
    return false;
  arrange();
  frameNeeded_ =
      shown_.frameNeeded.connect([this] { output_->requestFrame(); });
  frame_ = output_->frame.connect([this] { paint(); });
  changed_ = output_->changed.connect([this] { arrange(); });
  output_->requestFrame();
  return true;
}

Rect X11Compositor::layoutBox() const {
  return Rect(0, 0, output_->width(), output_->height());
}

std::vector<Rect> X11Compositor::monitors() const {
  std::vector<Rect> result;
  for (const kwx::x11::Monitor &monitor : output_->monitors()) {
    const Rect area(monitor.x, monitor.y, monitor.width, monitor.height);
    if (monitor.primary)
      result.insert(result.begin(), area);
    else
      result.push_back(area);
  }
  if (result.empty())
    result.push_back(layoutBox());
  return result;
}

void X11Compositor::arrange() {
  const Rect box = layoutBox();
  shown_.setSize(box.width(), box.height());
  background_.setSize(static_cast<float>(box.width()),
                      static_cast<float>(box.height()));
  shown_.damageWhole();
  layoutChanged.emit();
}

bool X11Compositor::setNightTemperature(int kelvin) {
  if (kelvin < kNightLightMinimum || kelvin > kNeutralTemperature)
    return false;
  if (kelvin != nightTemperature_) {
    nightTemperature_ = kelvin;
    shown_.setEncoding(nightLightEncoding(kelvin));
    shown_.damageWhole();
  }
  return true;
}

void X11Compositor::paint() {
  beforePaint.emit(kwx::anim::Clock::now());
  if (!shown_.needsFrame())
    return;
  const int width = shown_.width(), height = shown_.height();
  if (!swapchain_ || swapchain_->width() != width ||
      swapchain_->height() != height) {
    // Opaque, as the overlay window is.
    const std::uint32_t format = output_->formats().find(DRM_FORMAT_XRGB8888)
                                     ? DRM_FORMAT_XRGB8888
                                     : DRM_FORMAT_ARGB8888;
    const auto *modifiers = output_->formats().find(format);
    if (!modifiers) {
      logCritical("The X server takes no buffer LunaDash can draw.");
      return;
    }
    swapchain_ = std::make_unique<kwx::gfx::Swapchain>(
        output_->device(), width, height, format, modifiers->modifiers,
        kwx::gfx::Device::Render);
  }
  auto image = swapchain_->acquire();
  if (!image.buffer) {
    // Every buffer is still on screen: the next frame comes when one is free.
    output_->requestFrame();
    return;
  }
  kwx::Region damage = shown_.repaint(image.age);
  auto fence = graphics_->paint(shown_, image.buffer, image.age);
  if (!fence)
    return;
  output_->present(std::move(image.buffer), std::move(damage),
                   std::move(*fence), false);
}

} // namespace LunaDash
