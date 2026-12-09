#include "compositor/server/OutputCapture.hpp"

#include <drm_fourcc.h>
#include <poll.h>

#include <algorithm>
#include <cstring>
#include <ctime>

namespace LunaDash {

using kwx::wayland::CaptureFrame;
using kwx::wayland::CaptureSource;

namespace {

// How long a capture waits for the GPU.
constexpr int kFenceTimeoutMs = 1000;

bool waitFor(const kwx::UniqueFd &fence) {
  if (fence.get() < 0)
    return true;
  pollfd entry{fence.get(), POLLIN, 0};
  return poll(&entry, 1, kFenceTimeoutMs) == 1;
}

} // namespace

bool OutputCapture::readInto(kwx::scene::Output &copy,
                             kwx::gfx::Buffer &target) {
  // Read back from the GPU, then swizzled into the client's format.
  auto image = kwx::gfx::MemoryBuffer::create(copy.width(), copy.height(),
                                              DRM_FORMAT_ABGR8888);
  if (!server_.graphics().read(copy, *image))
    return false;
  const auto to = target.beginAccess();
  if (!to)
    return false;
  const bool swap =
      to->format == DRM_FORMAT_ARGB8888 || to->format == DRM_FORMAT_XRGB8888;
  for (int y = 0; y < copy.height(); ++y) {
    const std::uint8_t *from =
        image->data() + static_cast<std::size_t>(y) * image->stride();
    auto *line = static_cast<std::uint8_t *>(to->data) +
                 static_cast<std::size_t>(y) * to->stride;
    if (!swap) {
      std::memcpy(line, from, static_cast<std::size_t>(copy.width()) * 4);
      continue;
    }
    for (int x = 0; x < copy.width(); ++x) {
      line[x * 4 + 0] = from[x * 4 + 2];
      line[x * 4 + 1] = from[x * 4 + 1];
      line[x * 4 + 2] = from[x * 4 + 0];
      line[x * 4 + 3] = from[x * 4 + 3];
    }
  }
  target.endAccess();
  return true;
}

struct OutputCapture::Source {
  DisplayServer::Output *output;
  std::unique_ptr<CaptureSource> source;
  kwx::Signal<CaptureFrame &>::Connection frameRequested;
  kwx::Signal<>::Connection painted;
  // copy_with_damage frames, answered once the output paints again.
  struct Waiting {
    CaptureFrame *frame;
    kwx::Signal<>::Connection cancelled;
  };
  std::vector<std::unique_ptr<Waiting>> waiting;
};

std::unique_ptr<OutputCapture>
OutputCapture::create(DisplayServer &server, const kwx::scene::Node &cursor) {
  std::unique_ptr<OutputCapture> capture(new OutputCapture(server, cursor));
  return capture->capture_ ? std::move(capture) : nullptr;
}

OutputCapture::OutputCapture(DisplayServer &server,
                             const kwx::scene::Node &cursor)
    : server_(server), cursor_(cursor) {
  capture_ = kwx::wayland::ImageCapture::create(
      server.display(),
      {.output = [this](kwx::wayland::OutputGlobal &global) -> CaptureSource * {
         for (const auto &source : sources_)
           if (source->output->global() == &global)
             return source->source.get();
         return nullptr;
       },
       .toplevel = {}});
  for (const auto &output : server.outputs())
    add(*output);
  outputAdded_ = server.outputAdded.connect(
      [this](DisplayServer::Output &output) { add(output); });
  outputRemoved_ =
      server.outputRemoved.connect([this](DisplayServer::Output &output) {
        // Its captures stop.
        std::erase_if(sources_,
                      [&](const auto &s) { return s->output == &output; });
      });
  // Mode, scale or transform changes change what fits.
  layoutChanged_ = server.layoutChanged.connect([this] {
    for (const auto &source : sources_)
      source->source->setConstraints(constraints(*source->output));
  });
}

OutputCapture::~OutputCapture() = default;

kwx::wayland::CaptureConstraints
OutputCapture::constraints(const DisplayServer::Output &output) const {
  const kwx::scene::Output &shown =
      const_cast<DisplayServer::Output &>(output).shown().sceneOutput();
  kwx::wayland::CaptureConstraints constraints;
  constraints.width = shown.width();
  constraints.height = shown.height();
  constraints.shmFormats = {DRM_FORMAT_ARGB8888, DRM_FORMAT_XRGB8888,
                            DRM_FORMAT_ABGR8888, DRM_FORMAT_XBGR8888};
  constraints.dmabufDevice = server_.device().id();
  for (const auto &format : server_.graphics().renderFormats().formats())
    constraints.dmabufFormats.push_back({format.fourcc, format.modifiers});
  return constraints;
}

void OutputCapture::add(DisplayServer::Output &output) {
  auto source = std::make_unique<Source>();
  Source *raw = source.get();
  raw->output = &output;
  raw->source = std::make_unique<CaptureSource>(constraints(output));
  raw->frameRequested =
      raw->source->frameRequested.connect([this, raw](CaptureFrame &frame) {
        if (!frame.waitsForDamage()) {
          fill(*raw->output, frame);
          return;
        }
        auto waiting = std::make_unique<Source::Waiting>();
        waiting->frame = &frame;
        waiting->cancelled = frame.cancelled.connect([raw, frame = &frame] {
          std::erase_if(raw->waiting,
                        [frame](const auto &w) { return w->frame == frame; });
        });
        raw->waiting.push_back(std::move(waiting));
      });
  raw->painted = output.shown().painted.connect([this, raw] {
    for (const auto &waiting : std::exchange(raw->waiting, {}))
      fill(*raw->output, *waiting->frame);
  });
  sources_.push_back(std::move(source));
}

void OutputCapture::fill(DisplayServer::Output &output, CaptureFrame &frame) {
  const kwx::scene::Output &shown = output.shown().sceneOutput();
  const std::shared_ptr<kwx::gfx::Buffer> &target = frame.buffer();
  // The region, in output pixels, painted by an output of its own.
  const kwx::Rect &region = frame.region();
  kwx::scene::Output copy(server_.scene());
  copy.setScale(shown.scale());
  copy.setTransform(shown.transform());
  copy.setSize(region.width(), region.height());
  copy.setPosition(shown.x() + static_cast<int>(region.x() / shown.scale()),
                   shown.y() + static_cast<int>(region.y() / shown.scale()));
  if (!frame.paintCursor())
    copy.setExcluded(&cursor_);

  if (target->dmabuf()) {
    auto fence =
        server_.graphics().paint(copy, kwx::gfx::BufferLock(target), 0);
    if (!fence || !waitFor(*fence)) {
      frame.fail();
      return;
    }
  } else if (!readInto(copy, *target)) {
    frame.fail();
    return;
  }
  timespec now{};
  clock_gettime(CLOCK_MONOTONIC, &now);
  // Painted as the output shows it: turned as the output is.
  frame.ready(kwx::Region(kwx::Rect(0, 0, region.width(), region.height())),
              shown.transform(), now);
}

} // namespace LunaDash
