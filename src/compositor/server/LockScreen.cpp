#include "compositor/server/LockScreen.hpp"

#include <utility>

namespace LunaDash {

using kwx::wayland::SessionLock;
using kwx::wayland::SessionLockSurface;

struct LockScreen::Surface {
  SessionLockSurface *lock;
  kwx::wayland::SurfaceTree tree;
  // Mapped, and not yet seen by the pointer.
  bool fresh = false;
  kwx::Signal<>::Connection mapping;
  kwx::Signal<>::Connection committed;
  kwx::Signal<>::Connection destroying;
};

std::unique_ptr<LockScreen> LockScreen::create(DisplayServer &server,
                                               InputSeat &input) {
  auto manager = kwx::wayland::SessionLockManager::create(server.display());
  if (!manager)
    return nullptr;
  return std::unique_ptr<LockScreen>(
      new LockScreen(server, input, std::move(manager)));
}

LockScreen::LockScreen(
    DisplayServer &server, InputSeat &input,
    std::unique_ptr<kwx::wayland::SessionLockManager> manager)
    : server_(server), input_(input), manager_(std::move(manager)) {
  server.layers().lock.setEnabled(false);
  newLock_ =
      manager_->newLock.connect([this](SessionLock &lock) { take(lock); });
  layoutChanged_ = server.layoutChanged.connect([this] {
    if (!locked_)
      return;
    layoutBlanks();
    for (const auto &surface : surfaces_)
      place(*surface);
  });
}

LockScreen::~LockScreen() {
  if (locked_)
    input_.setLock(nullptr);
}

void LockScreen::take(SessionLock &lock) {
  // One locker at a time; a dead locker's session may be taken over.
  if (lock_) {
    lock.deny();
    return;
  }
  const bool wasLocked = locked_;
  lock_ = &lock;
  locked_ = true;
  kwx::scene::Tree &layer = server_.layers().lock;
  layer.setEnabled(true);
  layoutBlanks();
  input_.setLock(&layer);
  newSurface_ = lock.newSurface.connect(
      [this](SessionLockSurface &surface) { add(surface); });
  unlocked_ = lock.unlocked.connect([this] {
    drop();
    locked_ = false;
    server_.layers().lock.setEnabled(false);
    blanks_.clear();
    input_.setLock(nullptr);
    changed.emit(false);
  });
  // Died without unlocking: stay locked and blank.
  lockDestroying_ = lock.destroying.connect([this] { drop(); });
  // Every output is covered from the next frame on.
  lock.sendLocked();
  server_.scheduleFrames();
  if (!wasLocked)
    changed.emit(true);
}

void LockScreen::drop() {
  newSurface_.disconnect();
  unlocked_.disconnect();
  lockDestroying_.disconnect();
  lock_ = nullptr;
  surfaces_.clear();
}

void LockScreen::layoutBlanks() {
  blanks_.clear();
  for (const auto &output : server_.outputs()) {
    const Rect area = output->area();
    if (area.isEmpty())
      continue;
    auto blank = std::make_unique<kwx::scene::RectNode>(
        server_.layers().lock, static_cast<float>(area.width()),
        static_cast<float>(area.height()), kwx::render::Color{0, 0, 0, 1});
    blank->setPosition(static_cast<float>(area.x()),
                       static_cast<float>(area.y()));
    // Behind the lock surfaces.
    blank->lowerToBottom();
    blanks_.push_back(std::move(blank));
  }
}

void LockScreen::add(SessionLockSurface &lock) {
  auto surface = std::unique_ptr<Surface>(
      new Surface{&lock, {lock.surface(), server_.layers().lock}});
  Surface *raw = surface.get();
  raw->mapping = lock.mapping.connect([this, raw] {
    raw->fresh = true;
    if (!input_.seat().keyboardFocus())
      focusFirst();
  });
  // Shown with the commit that mapped it: it may be under the pointer.
  raw->committed = lock.surface().committed.connect([this, raw] {
    if (std::exchange(raw->fresh, false))
      input_.refocusPointer(0);
  });
  raw->destroying = lock.destroying.connect([this, raw] {
    const bool hadFocus =
        input_.seat().keyboardFocus() == &raw->lock->surface();
    std::erase_if(surfaces_, [raw](const auto &s) { return s.get() == raw; });
    if (hadFocus)
      focusFirst();
  });
  place(*raw);
  surfaces_.push_back(std::move(surface));
}

void LockScreen::place(Surface &surface) {
  // On its output, filling it.
  for (const auto &output : server_.outputs()) {
    if (!output->global() || output->global() != surface.lock->output())
      continue;
    const Rect area = output->area();
    surface.tree.tree().setPosition(static_cast<float>(area.x()),
                                    static_cast<float>(area.y()));
    surface.lock->configure(std::max(1, area.width()),
                            std::max(1, area.height()));
  }
}

void LockScreen::focusFirst() {
  for (const auto &surface : surfaces_)
    if (surface->lock->mapped()) {
      input_.focusKeyboard(&surface->lock->surface());
      return;
    }
  input_.focusKeyboard(nullptr);
}

} // namespace LunaDash
