#pragma once

#include "compositor/server/DisplayServer.hpp"

#include "krakenwx/wayland/server/protocols/ImageCapture.hpp"

#include <memory>
#include <vector>

namespace LunaDash {

// Screenshots and screencasts of outputs (ext-image-copy-capture and
// wlr-screencopy): each output is a capture source, painted into the
// client's buffer, a dmabuf directly or shared memory through a readback.
// Window captures come with the windows.
class OutputCapture {
public:
  // `cursor`: the cursor's tree, left out unless a capture asks for it.
  // nullptr when the globals cannot be made.
  static std::unique_ptr<OutputCapture> create(DisplayServer &server,
                                               const kwx::scene::Node &cursor);
  ~OutputCapture();
  OutputCapture(const OutputCapture &) = delete;
  OutputCapture &operator=(const OutputCapture &) = delete;

private:
  struct Source;
  OutputCapture(DisplayServer &server, const kwx::scene::Node &cursor);
  void add(DisplayServer::Output &output);
  kwx::wayland::CaptureConstraints
  constraints(const DisplayServer::Output &output) const;
  // Paints the output into the frame's buffer and answers it.
  void fill(DisplayServer::Output &output, kwx::wayland::CaptureFrame &frame);
  // Paints `copy` into shared memory, through the GPU's readback.
  bool readInto(kwx::scene::Output &copy, kwx::gfx::Buffer &target);

  DisplayServer &server_;
  const kwx::scene::Node &cursor_;
  std::vector<std::unique_ptr<Source>> sources_;
  std::unique_ptr<kwx::wayland::ImageCapture> capture_;
  kwx::Signal<DisplayServer::Output &>::Connection outputAdded_;
  kwx::Signal<DisplayServer::Output &>::Connection outputRemoved_;
  kwx::Signal<>::Connection layoutChanged_;
};

} // namespace LunaDash
