#pragma once

#include "compositor/display/Connections.hpp"
#include "core/geometry/Geometry.hpp"

#include <krakenwx/scene/Node.hpp>
#include <krakenwx/wayland/server/XdgShell.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace kwx::wayland {
class ForeignToplevel;
class ShellSurfaceTree;
class Surface;
class SurfaceTree;
class XWaylandSurface;
class XdgDecoration;
} // namespace kwx::wayland

namespace LunaDash {

enum class ClientType { XdgShell, X11 };

// A window: an xdg toplevel or an X11 window, where it is and what it is.
struct ClientWindow {
  ClientType type = ClientType::XdgShell;
  // The one its type has; the other is null.
  kwx::wayland::XdgToplevel *toplevel = nullptr;
  kwx::wayland::XWaylandSurface *x11 = nullptr;

  int id = 0;
  std::int64_t processId = 0;
  std::string appId;
  std::string title;
  std::string iconName;
  // An X11 window's own icon as a PNG, when it sets one; "" otherwise.
  std::string iconFile;
  int iconRevision = 0;
  bool utility = false;
  bool shellDialog = false;

  struct Scene {
    // At the window's place, in the layer it is in.
    std::unique_ptr<kwx::scene::Tree> tree;
    // What draws it: an xdg surface with its popups, or an X11 surface once
    // it has one. Placed so the window geometry starts at the tree's origin.
    std::unique_ptr<kwx::wayland::ShellSurfaceTree> xdg;
    std::unique_ptr<kwx::wayland::SurfaceTree> x11;

    // The window's surfaces without popups: they are clipped to the window,
    // rounded and have glass behind them. Null while there are none.
    kwx::scene::Tree *content() const;
    // The content with its popups, offset by the window geometry; scaled
    // while a resize stretches the last picture.
    kwx::scene::Tree *view() const;
  } scene;

  struct {
    int workspace = 0;
    bool mapped = false;
    bool minimized = false;
    bool maximized = false;
    bool fullscreen = false;
    bool floating = false;
  } state;

  struct {
    Rect geometry;
    Rect manualGeometry;        // moved or resized by hand while floating
    Size preferredFloatingSize; // the size it takes when it floats
    Size lastSize;              // the size last sent to the client
    Rect stackingGeometry;      // its place when stacking was last in use
    bool pending = false;       // a new tile, configured once it is placed
    bool manualResize = false;
    bool hiddenByMaximize = false;
    bool initialRuleApplied = false;
  } layout;

  // An xdg toplevel made its initial commit, so it can be configured.
  bool configurable = false;
  // What an xdg toplevel was last told to be.
  kwx::wayland::XdgToplevelConfigure configured;

  // The client's xdg-decoration object. LunaDash keeps decorations
  // client-side, so the application owns its titlebar.
  kwx::wayland::XdgDecoration *decoration = nullptr;

  // Stacking: the outline around the window (WindowBorders.cpp), the
  // bottom child of its tree; what it was last drawn with.
  struct {
    std::unique_ptr<kwx::scene::RectNode> outline;
    std::array<float, 4> color{};
    int radius = -1;
  } border;

  // Drawing only: visual effects, none of which moves the window.
  struct {
    Size animatedSize;
    double scaleX = 1.0, scaleY = 1.0;
    // What the content was last given (WindowEffects.cpp).
    std::optional<kwx::render::Box> clip;
    int radius = -1;
    bool glass = false;
    int glassGeneration = 0;
  } effects;

  // Its handle for taskbars and window capture while it is mapped, with
  // what listens to the handle's requests.
  std::unique_ptr<kwx::wayland::ForeignToplevel> foreign;
  Connections foreignRequests;

  // What it listens to on its toplevel or X11 window and surfaces.
  Connections connections;

  ClientWindow();
  ~ClientWindow();
  ClientWindow(const ClientWindow &) = delete;
  ClientWindow &operator=(const ClientWindow &) = delete;

  // The window's main surface; null for an X11 window without one yet.
  kwx::wayland::Surface *surface() const;
};

} // namespace LunaDash
