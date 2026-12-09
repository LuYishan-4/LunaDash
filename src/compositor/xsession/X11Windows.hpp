#pragma once

#include "compositor/xsession/X11Compositor.hpp"

#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace LunaDash {

// The X11 session's windows in the scene, and how they are managed until
// the shared window policy takes them: each window is drawn in the layer
// its type belongs to (desktop, normal, docks on top, fullscreen, menus and
// tooltips above all), new windows are centred in the work area and focused,
// a click focuses and raises, and docks' struts make the work area.
class X11Windows {
public:
  explicit X11Windows(X11Compositor &compositor);
  ~X11Windows();
  X11Windows(const X11Windows &) = delete;
  X11Windows &operator=(const X11Windows &) = delete;

  // Gives `window` the keyboard and raises it with its transients.
  void focus(kwx::x11::Window &window);
  // The window drawn at (x, y) in root coordinates.
  kwx::x11::Window *windowAt(double x, double y) const;
  // The scene node showing `window`.
  const kwx::scene::BufferNode *node(const kwx::x11::Window &window) const;
  // The screen less what docks reserve; maximized windows fill a monitor's
  // part of it.
  Rect workArea() const { return workArea_; }
  Rect workArea(const Rect &monitor) const;

  kwx::Signal<> workAreaChanged;

private:
  struct Managed;
  void add(kwx::x11::Window &window);
  void remove(kwx::x11::Window &window);
  Managed *find(const kwx::x11::Window &window) const;
  kwx::scene::Tree &layerFor(const kwx::x11::Window &window) const;
  void show(Managed &managed);
  void place(Managed &managed);
  void raise(Managed &managed);
  void maximize(Managed &managed, bool maximized);
  void fullscreen(Managed &managed, bool fullscreen);
  void minimize(Managed &managed, bool minimized);
  // Back to the topmost window that takes focus, after the focused one went.
  void focusNext(const kwx::x11::Window *leaving);
  // The monitor holding most of `area`.
  Rect monitorFor(const Rect &area) const;
  void updateWorkArea();

  X11Compositor &compositor_;
  std::map<const kwx::x11::Window *, std::unique_ptr<Managed>> windows_;
  Rect workArea_;
  kwx::Signal<kwx::x11::Window &>::Connection newWindow_;
  kwx::Signal<std::uint32_t, std::uint32_t, bool>::Connection button_;
  kwx::Signal<>::Connection layoutChanged_;
};

} // namespace LunaDash
