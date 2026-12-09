#include "compositor/xsession/X11Windows.hpp"

#include "krakenwx/xproto/Properties.hpp"

#include <algorithm>

namespace LunaDash {

using kwx::x11::Window;
namespace xproto = kwx::xproto;

namespace {

Rect geometry(const Window &window) {
  return Rect(window.x(), window.y(), window.width(), window.height());
}

bool isDock(const Window &window) {
  return window.windowTypes() & xproto::Dock;
}

bool isDesktop(const Window &window) {
  return window.windowTypes() & xproto::Desktop;
}

// Managed by the policy: placed, focused, raised, maximized.
bool managed(const Window &window) {
  return !window.overrideRedirect() && !isDock(window) && !isDesktop(window);
}

} // namespace

struct X11Windows::Managed {
  Window *window;
  std::unique_ptr<kwx::scene::BufferNode> node;
  // Its geometry before it was maximized or made fullscreen.
  std::optional<Rect> restore;
  bool placed = false;
  std::vector<std::shared_ptr<void>> connections;

  template <typename Connection> void keep(Connection connection) {
    connections.push_back(std::make_shared<Connection>(std::move(connection)));
  }
};

X11Windows::X11Windows(X11Compositor &compositor)
    : compositor_(compositor), workArea_(compositor.layoutBox()) {
  for (xproto::Window *window : compositor.windowManager().windows())
    add(static_cast<Window &>(*window));
  newWindow_ = compositor.windowManager().newWindow.connect(
      [this](Window &window) { add(window); });
  // A click focuses and raises what it lands on; X gives the click to the
  // client as well.
  button_ = compositor.input().pointerButton.connect(
      [this](std::uint32_t, std::uint32_t, bool pressed) {
        kwx::x11::Input &input = compositor_.input();
        if (Window *window = windowAt(input.pointerX(), input.pointerY());
            pressed && window && managed(*window))
          focus(*window);
      });
  layoutChanged_ = compositor.layoutChanged.connect([this] {
    updateWorkArea();
    for (const auto &[window, managed] : windows_) {
      if (managed->window->fullscreen())
        fullscreen(*managed, true);
      else if (managed->window->maximized())
        maximize(*managed, true);
    }
  });
  updateWorkArea();
}

X11Windows::~X11Windows() = default;

X11Windows::Managed *X11Windows::find(const Window &window) const {
  const auto found = windows_.find(&window);
  return found == windows_.end() ? nullptr : found->second.get();
}

const kwx::scene::BufferNode *X11Windows::node(const Window &window) const {
  const Managed *managed = find(window);
  return managed ? managed->node.get() : nullptr;
}

Window *X11Windows::windowAt(double x, double y) const {
  const auto hit = compositor_.scene().nodeAt(x, y);
  if (!hit || !hit->node->data)
    return nullptr;
  auto *window = static_cast<Window *>(hit->node->data);
  return find(*window) ? window : nullptr;
}

kwx::scene::Tree &X11Windows::layerFor(const Window &window) const {
  SceneLayers &layers = compositor_.layers();
  if (window.overrideRedirect())
    return layers.overlay;
  if (isDesktop(window))
    return layers.background;
  if (isDock(window))
    return layers.top;
  return window.fullscreen() ? layers.fullscreen : layers.normal;
}

void X11Windows::add(Window &window) {
  auto record = std::make_unique<Managed>();
  Managed &m = *record;
  m.window = &window;
  m.node = std::make_unique<kwx::scene::BufferNode>(layerFor(window));
  m.node->data = &window;
  m.node->setEnabled(false);
  windows_.emplace(&window, std::move(record));

  m.keep(window.mapping.connect([this, &m] {
    show(m);
    if (!managed(*m.window))
      return;
    if (!std::exchange(m.placed, true))
      place(m);
    if (m.window->wantsFocus() && !m.window->minimized())
      focus(*m.window);
    else
      raise(m);
  }));
  m.keep(window.unmapping.connect([this, &m] {
    m.node->setEnabled(false);
    m.node->setBuffer(nullptr);
    if (m.window->focused())
      focusNext(m.window);
  }));
  m.keep(window.bufferChanged.connect([this, &m] { show(m); }));
  m.keep(window.damaged.connect([&m](const kwx::Region &damage) {
    m.node->setBuffer(m.window->buffer(), &damage);
  }));
  m.keep(window.geometryChanged.connect([&m] {
    m.node->setPosition(static_cast<float>(m.window->x()),
                        static_cast<float>(m.window->y()));
  }));
  m.keep(window.requestConfigure.connect(
      [&m](const Window::ConfigureRequest &request) {
        Window &w = *m.window;
        // Fullscreen and maximized windows keep their size; the reply says
        // so.
        if (w.fullscreen() || w.maximized() || !managed(w)) {
          if (!managed(w))
            w.configure(request.x, request.y, request.width, request.height);
          else
            w.configure(w.x(), w.y(), w.width(), w.height());
          return;
        }
        w.configure(request.x, request.y, request.width, request.height);
      }));
  m.keep(window.requestActivate.connect([this, &m] {
    if (m.window->minimized())
      minimize(m, false);
    focus(*m.window);
  }));
  m.keep(window.requestMaximize.connect(
      [this, &m](bool maximized) { maximize(m, maximized); }));
  m.keep(window.requestFullscreen.connect(
      [this, &m](bool on) { fullscreen(m, on); }));
  m.keep(window.requestMinimize.connect(
      [this, &m](bool minimized) { minimize(m, minimized); }));
  m.keep(window.hintsChanged.connect(
      [this, &m] { m.node->reparent(layerFor(*m.window)); }));
  m.keep(window.strutChanged.connect([this] { updateWorkArea(); }));
  m.keep(window.destroying.connect([this, &window] { remove(window); }));

  m.node->setPosition(static_cast<float>(window.x()),
                      static_cast<float>(window.y()));
  if (window.mapped())
    show(m);
}

void X11Windows::remove(Window &window) {
  const bool focused = window.focused();
  const bool dock = isDock(window);
  windows_.erase(&window);
  if (focused)
    focusNext(&window);
  if (dock)
    updateWorkArea();
}

void X11Windows::show(Managed &m) {
  const auto &buffer = m.window->buffer();
  m.node->setBuffer(buffer);
  if (buffer)
    m.node->setSize(static_cast<float>(buffer->width()),
                    static_cast<float>(buffer->height()));
  m.node->setEnabled(buffer && !m.window->minimized());
  if (isDock(*m.window))
    updateWorkArea();
}

void X11Windows::place(Managed &m) {
  Window &w = *m.window;
  if (w.sizeHints().userPosition || w.sizeHints().programPosition ||
      w.parent() || w.fullscreen() || w.maximized())
    return;
  // Centred in the work area of the primary monitor, as large as fits.
  const Rect area = workArea(compositor_.monitors().front());
  const int width = std::min(w.width(), area.width());
  const int height = std::min(w.height(), area.height());
  w.configure(area.x() + (area.width() - width) / 2,
              area.y() + (area.height() - height) / 2, width, height);
}

void X11Windows::raise(Managed &m) {
  m.node->raiseToTop();
  m.window->restack(nullptr, true);
  // Its dialogs stay above it.
  for (const auto &[window, other] : windows_)
    if (other->window->parent() == m.window && other.get() != &m)
      raise(*other);
}

void X11Windows::focus(Window &window) {
  Managed *m = find(window);
  if (!m)
    return;
  if (window.wantsFocus())
    window.activate(true);
  raise(*m);
}

void X11Windows::focusNext(const Window *leaving) {
  // Topmost first: the normal layer's children are bottom to top.
  const auto &children = compositor_.layers().normal.children();
  for (auto it = children.rbegin(); it != children.rend(); ++it) {
    auto *window = static_cast<Window *>((*it)->data);
    if (window && window != leaving && window->mapped() &&
        !window->minimized() && window->wantsFocus()) {
      focus(*window);
      return;
    }
  }
  if (leaving && leaving->focused())
    const_cast<Window *>(leaving)->activate(false);
}

void X11Windows::maximize(Managed &m, bool maximized) {
  Window &w = *m.window;
  if (maximized) {
    if (!w.maximized() && !w.fullscreen())
      m.restore = geometry(w);
    w.setMaximized(true);
    const Rect area = workArea(monitorFor(geometry(w)));
    w.configure(area.x(), area.y(), area.width(), area.height());
  } else if (w.maximized()) {
    w.setMaximized(false);
    if (const auto restore = std::exchange(m.restore, std::nullopt))
      w.configure(restore->x(), restore->y(), restore->width(),
                  restore->height());
  }
}

void X11Windows::fullscreen(Managed &m, bool on) {
  Window &w = *m.window;
  if (on) {
    if (!w.maximized() && !w.fullscreen())
      m.restore = geometry(w);
    w.setFullscreen(true);
    const Rect monitor = monitorFor(geometry(w));
    w.configure(monitor.x(), monitor.y(), monitor.width(), monitor.height());
    m.node->reparent(compositor_.layers().fullscreen);
    raise(m);
  } else if (w.fullscreen()) {
    w.setFullscreen(false);
    m.node->reparent(compositor_.layers().normal);
    if (w.maximized()) {
      maximize(m, true);
    } else if (const auto restore = std::exchange(m.restore, std::nullopt)) {
      w.configure(restore->x(), restore->y(), restore->width(),
                  restore->height());
    }
  }
}

void X11Windows::minimize(Managed &m, bool minimized) {
  m.window->setMinimized(minimized);
  m.node->setEnabled(!minimized && m.window->mapped());
  if (minimized && m.window->focused())
    focusNext(m.window);
}

Rect X11Windows::monitorFor(const Rect &area) const {
  const std::vector<Rect> monitors = compositor_.monitors();
  const Rect *best = &monitors.front();
  long bestOverlap = -1;
  for (const Rect &monitor : monitors) {
    const Rect overlap = monitor.intersected(area);
    const long size = overlap.isEmpty() ? 0
                                        : static_cast<long>(overlap.width()) *
                                              overlap.height();
    if (size > bestOverlap) {
      bestOverlap = size;
      best = &monitor;
    }
  }
  return *best;
}

Rect X11Windows::workArea(const Rect &monitor) const {
  const Rect area = monitor.intersected(workArea_);
  return area.isEmpty() ? monitor : area;
}

void X11Windows::updateWorkArea() {
  // Struts reach in from the screen's edges.
  const Rect screen = compositor_.layoutBox();
  int left = 0, right = 0, top = 0, bottom = 0;
  for (const auto &[window, m] : windows_) {
    if (!isDock(*window) || !window->mapped())
      continue;
    const xproto::Strut &strut = window->strut();
    left = std::max(left, strut.left);
    right = std::max(right, strut.right);
    top = std::max(top, strut.top);
    bottom = std::max(bottom, strut.bottom);
  }
  const Rect area(screen.x() + left, screen.y() + top,
                  std::max(1, screen.width() - left - right),
                  std::max(1, screen.height() - top - bottom));
  if (area == workArea_)
    return;
  workArea_ = area;
  compositor_.windowManager().setWorkArea(area.x(), area.y(), area.width(),
                                          area.height());
  for (const auto &[window, m] : windows_)
    if (window->maximized() && !window->fullscreen())
      maximize(*m, true);
  workAreaChanged.emit();
}

} // namespace LunaDash
