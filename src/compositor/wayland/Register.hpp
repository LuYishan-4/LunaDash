#pragma once

#include "compositor/display/Connections.hpp"
#include "compositor/display/MainLoop.hpp"
#include "compositor/server/DisplayServer.hpp"
#include "compositor/server/DisplaySettings.hpp"
#include "compositor/server/ClipboardKeeper.hpp"
#include "compositor/server/InputSeat.hpp"
#include "compositor/server/LayerSurfaces.hpp"
#include "compositor/server/LockScreen.hpp"
#include "compositor/server/OutputCapture.hpp"
#include "compositor/server/X11Display.hpp"
#include "compositor/session/SessionSplash.hpp"
#include "compositor/session/ShellHold.hpp"
#include "compositor/wayland/WaylandCompositor.hpp"
#include "compositor/wayland/WorkspaceProtocol.hpp"
#include "compositor/window/animation/SceneAnimation.hpp"

#include <krakenwx/anim/Animator.hpp>
#include <krakenwx/wayland/server/protocols/XdgActivation.hpp>
#include <krakenwx/wayland/server/protocols/XdgForeign.hpp>
#include <krakenwx/wayland/server/protocols/XdgDecoration.hpp>
#include <krakenwx/scene/Node.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

struct wl_client;

namespace kwx::wayland {
class BackgroundEffectManager;
class ForeignToplevels;
class LayerSurface;
class Surface;
class XWaylandSurface;
class XdgDecorationManager;
class XdgToplevel;
} // namespace kwx::wayland

namespace LunaDash {

// What the compositor runs on: KrakenWX's display server with LunaDash's
// input, shells and protocols, and the state its window policy keeps.
class WaylandCompositor::Impl {
public:
  explicit Impl(WaylandCompositor *owner);
  ~Impl();
  Impl(const Impl &) = delete;
  Impl &operator=(const Impl &) = delete;

  WaylandCompositor *q = nullptr;
  // The command-line options, owned by the compositor.
  const CompositorOptions &options() const { return q->options_; }

  // Runtime.cpp: the display server and what runs on it.
  bool initialize();
  // Opens the client sockets.
  bool start();
  // Clients, windows and the scene go; the loop stays for its other owners.
  void releaseRuntime();
  bool fail(const std::string &message);
  int runEventLoop(bool profile);
  void terminateEventLoop(int exitCode);
  bool scheduleCallback(int delayMilliseconds, std::function<void()> callback);
  kwx::EventLoop &eventLoop() { return mainLoop->loop(); }
  SceneLayers &layers() { return server->layers(); }
  void scheduleFrames();
  // The primary output's size in layout coordinates.
  Size outputSize() const;
  Rect layoutBox() const;
  // Background, layer-shell work area and window layout after a change.
  void relayoutOutputs();
  void loadOutputSizePreferences();
  Json displaySnapshot() const;
  void updateNightLight();
  bool sessionLocked() const { return lockScreen && lockScreen->locked(); }
  void sessionLockChanged(bool locked);

  // Every frame: animations, the overview, the splash, window effects.
  void beforePaint(kwx::anim::Time time);
  // Before each frame of `output`: tearing, variable refresh and the content
  // type follow the window filling it (compositor/wayland/Runtime.cpp).
  void presentOutput(DisplayServer::Output &output);
  // The compositor's own work before each frame is painted.
  struct FrameWork {
    std::uint64_t frames = 0;
    std::uint64_t slow = 0;
    std::int64_t lastUsec = 0;
    std::int64_t maxUsec = 0;
  } frameWork;

  // Made first: the compositor's services run on it before the display
  // server starts, and stop after it.
  std::unique_ptr<MainLoop> mainLoop;
  std::unique_ptr<DisplayServer> server;
  std::unique_ptr<DisplaySettings> displaySettings;
  std::unique_ptr<InputSeat> input;
  std::unique_ptr<ClipboardKeeper> clipboard;
  // Black behind a fullscreen window, at the bottom of its layer.
  std::unique_ptr<kwx::scene::RectNode> fullscreenBackdrop;
  std::unique_ptr<LayerSurfaces> layerSurfaces;
  std::unique_ptr<LockScreen> lockScreen;
  std::unique_ptr<OutputCapture> outputCapture;
  std::unique_ptr<X11Display> x11;
  std::unique_ptr<kwx::wayland::XdgDecorationManager> decorations;
  std::unique_ptr<kwx::wayland::XdgActivation> activation;
  // Dialogs of other clients' windows, a portal's over a shell panel too.
  std::unique_ptr<kwx::wayland::XdgForeign> foreign;
  std::unique_ptr<kwx::wayland::ForeignToplevels> foreignToplevels;
  std::unique_ptr<kwx::wayland::BackgroundEffectManager> backgroundEffects;
  // ext-workspace-v1 (updated by WaylandCompositor::arrange).
  std::unique_ptr<WorkspaceProtocol> workspaceProtocol;
  Connections connections;

  // The desktop preference virtualOutputSize: the size a nested or headless
  // output starts at. Read once and again after preferences change.
  Size virtualOutputSize;
  // Where windows go: the primary output less the panels' zones.
  Rect usableArea;

  // The session splash, above everything while the shell starts.
  std::unique_ptr<SessionSplash> splash;
  std::shared_ptr<ShellHold> shellHold;
  void showSplash();
  // The desktop is up (or will not come): the splash fades out.
  void finishSplash();
  // The session shell's process and its connection, once it has one.
  pid_t shellProcess = -1;
  wl_client *shellClient = nullptr;
  // --demo: the shell's first connection opens Welcome, once.
  bool demoWelcomeSent = false;
  // Keeps the shell's picture if it goes away (SessionShell.cpp).
  void watchShellClient(const kwx::wayland::LayerSurface &surface);
  void holdShell();
  // Layer surfaces whose last picture the hold keeps: they do not animate
  // away as they unmap.
  std::vector<const kwx::wayland::LayerSurface *> heldLayers;
  void finishShellHold(int delayMs);

  // Windows (Windows.cpp).
  void addXdgToplevel(kwx::wayland::XdgToplevel &toplevel);
  void configureInitialToplevel(ClientWindow *client);
  void windowMapped(ClientWindow *client);
  void windowUnmapped(ClientWindow *client);
  void addX11Window(kwx::wayland::XWaylandSurface &surface);
  // The window `surface` belongs to, through subsurfaces and popups.
  ClientWindow *clientForSurface(const kwx::wayland::Surface *surface) const;
  void updateForeignToplevel(ClientWindow *client);
  void watchDecoration(kwx::wayland::XdgDecoration &decoration);
  void applyDecorationMode(ClientWindow *client);
  // A client with a valid token asks for one of its windows to be focused.
  void activate(const kwx::wayland::XdgActivation::Request &request);
  // Clip, corners, glass and opacity of a window (WindowEffects.cpp).
  void updateWindowEffects(ClientWindow *client);
  void updateWindowEffects();
  // Rounded corners of a window, 0 when it has none.
  int windowRadius(const ClientWindow &client) const;
  bool eyeCareActive = false;
  // The glass behind windows and the layer surfaces that ask for it;
  // unset while blur is off. Bumped generation: everything takes it again.
  std::optional<kwx::scene::Blur> glass;
  int glassGeneration = 0;
  void configureGlass(bool enabled, int radius);
  float steadyWindowOpacity = 0.90f;

  // Layer surfaces (Layers.cpp): animations, keyboard focus, the shell.
  void watchLayerSurfaces();
  void restoreLayerFocus();
  // The layer surface taking the keyboard on demand that `surface` is part
  // of: it takes the keyboard when pressed and keeps it until something else
  // does, or until it is gone.
  const kwx::wayland::LayerSurface *
  onDemandLayer(const kwx::wayland::Surface *surface) const;
  // A shell overlay (a layer surface taking the keyboard) is up.
  bool shellOverlayHasKeyboard() const;
  int mappedLayerCount() const;
  // A layer surface slides in and out (not the wallpaper, the screenshot
  // selection, or while the screen is being captured).
  bool animatesLayer(const LayerSurfaces::Layer &layer) const;

  // Input (Input.cpp): bindings, the window switcher, pointer policy.
  void watchInput();
  void focusSurface(kwx::wayland::Surface *surface);
  void setCursorImage(const std::string &name);
  std::string cursorImage = "default";
  // Sends the pointer to what is under it once, on the next loop pass.
  void schedulePointerRebase();
  bool pointerRebaseScheduled = false;
  bool metaTapPending = false;
  std::uint32_t metaTapKey = 0;
  bool orbitPointerConsumed = false;
  bool handleKey(const InputSeat::KeyPress &key);
  bool handleButton(std::uint32_t button, bool pressed);
  bool handlePointerMotion();
  bool handleScroll(const InputDevices::Scroll &scroll, double speed);

  // Moving and resizing windows with the pointer (WindowPointer.cpp).
  int pointerWindow = 0;
  // The tile a dragged window is over, and the xdg edge it splits it on (0
  // swaps the two).
  int pointerTarget = 0;
  int pointerEdge = 0;
  bool pointerResize = false;
  bool pointerClientGrab = false;
  std::uint32_t pointerResizeEdges = 0;
  std::uint32_t pointerButton = 0;
  PointF pointerLast;
  // Where the drag began, and the window then: stacking windows follow the
  // pointer's whole travel from there, so snapping never drifts.
  PointF pointerOrigin;
  Rect pointerStartGeometry;
  // A maximized or quick-tiled stacking window being moved goes back to its
  // own size once the pointer has moved.
  bool pointerRestore = false;
  // Where releasing a dragged stacking window would quick-tile it (xdg edges;
  // top alone maximizes), shown by an outline under the window.
  std::uint32_t pointerQuickTile = 0;
  std::unique_ptr<kwx::scene::RectNode> quickTileOutline;
  // A tiled window being dragged follows the pointer itself, outside its slot.
  bool pointerFollowing = false;
  // While arrange() lays windows out for a new window style.
  bool styleSwitch = false;
  bool beginWindowPointer(std::uint32_t button);
  // A client asks to be moved (no edges) or resized with the pointer held.
  bool beginClientWindowPointer(ClientWindow *client, std::uint32_t edges);
  // Pressing just outside a stacking window's edge resizes it from there.
  bool beginBorderResize(std::uint32_t button);
  // The edges of the window whose resize border is at (x, y), 0 for none.
  std::uint32_t resizeEdgesAt(double x, double y, ClientWindow **client) const;
  // The xdg edges the pointer can resize `client` from.
  std::uint32_t resizableEdges(const ClientWindow &client) const;
  void startWindowPointer(ClientWindow *client, std::uint32_t button,
                          std::uint32_t edges, bool clientGrab);
  // A translucent outline under `client` at `outline`; hidden when invalid.
  void showOutline(const Rect &outline, ClientWindow *client);
  void showQuickTile(std::uint32_t edges, const Rect &outline,
                     ClientWindow *client);
  bool updateWindowPointer();
  void finishWindowPointer(bool apply);

  // Stacking windows' outlines (WindowBorders.cpp): premultiplied colours for
  // the focused window and the others (applyVisualPreferences).
  std::array<float, 4> borderFocused{};
  std::array<float, 4> borderUnfocused{};
  void updateWindowBorder(ClientWindow *client);

  std::chrono::steady_clock::time_point startedAt =
      std::chrono::steady_clock::now();
  int exitCode = 0;
};

} // namespace LunaDash
