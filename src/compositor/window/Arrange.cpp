#include "compositor/client/ClientWindow.hpp"
#include "compositor/client/ClientWindowControl.hpp"
#include <krakenwx/wayland/server/protocols/BackgroundEffect.hpp>
#include "compositor/wayland/Register.hpp"
#include "compositor/wayland/WaylandCompositor.hpp"
#include "compositor/window/WindowRules.hpp"
#include "compositor/window/WindowTemplate.hpp"
#include "compositor/window/WindowTuning.hpp"
#include "compositor/window/animation/AnimationProfile.hpp"
#include "compositor/display/HexColor.hpp"
#include "config/appearance/AppearancePalette.hpp"
#include "config/desktop/DesktopPreferences.hpp"
#include "config/desktop/PreferenceKeys.hpp"
#include "core/json/JsonAccess.hpp"
#include "core/log/StallTrace.hpp"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace LunaDash {
namespace {


template <typename Clients>
bool belongsToWindow(const ClientWindow &client, const ClientWindow *owner,
                     const Clients &clients) {
  if (!owner)
    return false;
  return &client == owner ||
         clientIsTransientOf(&client, owner, clients.size());
}

} // namespace

void WaylandCompositor::applyVisualPreferences(const Json &preferences) {
  d->eyeCareActive = preferenceValue(preferences, Preference::eyeCare);
  const bool blur =
      preferenceValue(preferences, Preference::blur) && !d->eyeCareActive;
  d->steadyWindowOpacity =
      d->eyeCareActive
          ? 1.0f
          : preferenceValue(preferences, Preference::windowOpacity) / 100.0f;
  // Keep the backdrop visible through clients that render fully opaque buffers.
  if (blur)
    d->steadyWindowOpacity = std::min(d->steadyWindowOpacity, 0.84f);
  // Tell ext-background-effect-v1 clients whether the blur they ask for is applied.
  if (d->backgroundEffects)
    d->backgroundEffects->setBlurAvailable(blur);
  d->configureGlass(blur, preferenceValue(preferences, Preference::blurRadius));
  d->resizeFillsGaps = preferenceValue(preferences, Preference::resizeFillsGaps);
  d->focusFrame.reset();
  if (preferenceValue(preferences, Preference::focusFrame)) {
    float rgba[4] = {0.61f, 0.80f, 0.98f, 1.0f};
    const std::string own(preferenceValue(preferences, Preference::focusFrameColor));
    if (!parseHexColor(own, rgba))
      parseHexColor(jsonString(preferences, "accent"), rgba);
    d->focusFrame = kwx::render::Color{rgba[0], rgba[1], rgba[2], rgba[3]};
  }
}

bool WaylandCompositor::selectWindowTemplate() {
  if (windowTemplate_)
    return false;
  windowTemplate_ = &defaultWindowTemplate();
  windowLayout_ = createWindowLayout(*windowTemplate_);
  return true;
}

Rect WaylandCompositor::floatingGeometry(const ClientWindow &client,
                                         const Rect &area) const {
  if (client.state.maximized)
    return area;
  const Size preferred = client.layout.preferredFloatingSize.isValid()
                             ? client.layout.preferredFloatingSize
                             : WindowTuning::defaultFloatingSize;
  const Size bounded(std::min(preferred.width(), area.width()),
                     std::min(preferred.height(), area.height()));
  // nkwx-zone placed it when it opened (window/WindowZones.cpp).
  if (inZone(client) && client.layout.manualGeometry.isValid())
    return client.layout.manualGeometry;
  Rect centered(area.x() + (area.width() - bounded.width()) / 2,
                area.y() + (area.height() - bounded.height()) / 2,
                bounded.width(), bounded.height());
  // Others already there: step down and right, so each stays in sight.
  const auto taken = [&](const Rect &place) {
    return std::ranges::any_of(clients_, [&](const auto &other) {
      return other.get() != &client && other->state.mapped &&
             other->state.floating && !other->state.minimized &&
             other->state.workspace == client.state.workspace &&
             other->layout.geometry.topLeft() == place.topLeft();
    });
  };
  for (int step = 0; step < 8 && taken(centered); ++step)
    centered.translate(WindowTuning::cascadeStep, WindowTuning::cascadeStep);
  auto geometry = client.layout.manualGeometry.isValid() && !clientIsSplash(client)
                      ? client.layout.manualGeometry
                      : centered;
  geometry.setSize(geometry.size().boundedTo(area.size()));
  geometry.moveLeft(std::clamp(geometry.x(), area.left(),
                               area.right() - geometry.width() + 1));
  geometry.moveTop(std::clamp(geometry.y(), area.top(),
                              area.bottom() - geometry.height() + 1));
  return geometry;
}

int WaylandCompositor::outerGap() const {
  const auto settings = currentWindowLayoutSettings();
  return jsonContains(settings, "outerGap") ? jsonInt(settings, "outerGap")
                                            : layoutGap();
}

int WaylandCompositor::layoutGap() const {
  const auto settings = currentWindowLayoutSettings();
  return jsonContains(settings, "gap")
             ? jsonInt(settings, "gap")
             : preferenceValue(desktopPreferences(), Preference::gap);
}

Rect WaylandCompositor::workArea() const {
  Rect area = d->usableArea;
  const int gap = outerGap();
  area.adjust(gap, gap, -gap, -gap);
  if (area.width() < 1)
    area.setWidth(1);
  if (area.height() < 1)
    area.setHeight(1);
  return area;
}

void WaylandCompositor::configure(ClientWindow *client,
                                  const Rect &rectangle) {
  if (!clientReady(client) || !client->scene.tree)
    return;
  const Rect previous = client->layout.geometry;
  client->layout.geometry = rectangle;
  if (previous != rectangle)
    zoneMoved(*client);
  // Only the window under the pointer follows it directly; everything else,
  // the windows it pushes aside included, moves on the shared spring.
  const bool dragged = d->pointerWindow == client->id;
  const auto kind = std::exchange(client->layout.stateTransition, false)
                        ? SceneAnimation::Relayout::Maximize
                        : SceneAnimation::Relayout::Layout;
  if (dragged && d->pointerFollowing) {
    // The pointer places it until it is dropped (finishWindowPointer).
  } else if (windowAnimations_)
    windowAnimations_->relayout(
        client->scene.tree.get(), animationRectangle(previous),
        animationRectangle(rectangle),
        client->state.mapped && client->scene.tree->enabled() &&
            !client->layout.manualResize && !dragged,
        nullptr, kind);
  else
    client->scene.tree->setPosition(static_cast<float>(rectangle.x()),
                                    static_cast<float>(rectangle.y()));
  configureClientSurface(client, rectangle);
}


ClientWindow *WaylandCompositor::workspaceFullscreen() const {
  for (const auto &candidate : clients_)
    if (candidate->state.mapped && !candidate->state.minimized &&
        candidate->state.fullscreen &&
        candidate->state.workspace == workspace_ && !candidate->utility)
      return candidate.get();
  return nullptr;
}

bool WaylandCompositor::steppedAsideFor(const ClientWindow &fullscreen) const {
  return focused_ && focused_ != &fullscreen &&
         focused_->state.workspace == fullscreen.state.workspace &&
         focused_->state.mapped && !focused_->state.minimized &&
         !focused_->utility && !belongsToWindow(*focused_, &fullscreen, clients_);
}

Rect WaylandCompositor::columnGeometry(const ClientWindow &client) const {
  if (!client.state.fullscreen || client.state.floating)
    return client.layout.geometry;
  for (const auto &placement :
       windowLayout_->presentation(client.state.workspace, workArea()))
    if (static_cast<int>(placement.window) == client.id &&
        placement.geometry.isValid())
      return placement.geometry;
  return client.layout.geometry;
}

bool WaylandCompositor::refusesMinimize(const ClientWindow &client,
                                        bool minimize) const {
  return minimize && client.state.fullscreen;
}

void WaylandCompositor::arrange() {
  if (!d || !d->server)
    return;
  StallTrace::Section trace("arrange");



  d->schedulePointerRebase();
  compactWorkspaces();


  const int slide = std::exchange(workspaceSlide_, 0);

  const bool inOverview = overviewShown();


  const int slideDistance =
      slide * (std::max(1, d->outputSize().height()) + WindowTuning::workspaceSlideGap);
  const auto preferences = desktopPreferences();
  applyVisualPreferences(preferences);
  if (d->server)
    d->server->setPresentationPreferences(presentationPreferences(preferences));
  selectWindowTemplate();



  if (windowAnimations_)
    windowAnimations_->configure(
        sceneAnimationOptions(preferences, windowTemplate_->motion));
  const int count = workspaceCount();
  workspace_ = std::clamp(workspace_, 0, std::max(0, count - 1));
  const Rect area = workArea();
  const Size output = d->outputSize();
  const Rect fullscreenArea(0, 0, std::max(1, output.width()),
                            std::max(1, output.height()));
  setZoneScreen(fullscreenArea, area);
  windowLayout_->configure(currentWindowLayoutSettings());

  ClientWindow *fullscreenClient = workspaceFullscreen();


  ClientWindow *steppedAside = fullscreenClient && steppedAsideFor(*fullscreenClient)
                                   ? std::exchange(fullscreenClient, nullptr)
                                   : nullptr;
  if (d->fullscreenBackdrop) {
    d->fullscreenBackdrop->setSize(fullscreenArea.width(),
                                   fullscreenArea.height());
    d->fullscreenBackdrop->setEnabled(fullscreenClient != nullptr);
  }

  // Keep the layout's window set in step with the clients.
  for (const auto &client : clients_) {
    client->state.workspace = std::min(client->state.workspace, count - 1);
    // A floating window's own size, as it first drew itself; a tile's size
    // is the layout's, not its own.
    if (client->state.mapped && !client->layout.preferredFloatingSize.isValid() &&
        client->state.floating) {
      const Size committed = clientCommittedSize(*client);
      if (committed.width() > 0 && committed.height() > 0)
        client->layout.preferredFloatingSize = committed;
    }
    if (!windowUsesManagedLayout(*client)) {
      windowLayout_->remove(client->id);
      continue;
    }


    windowLayout_->insert(client->state.workspace, client->id);
    windowLayout_->moveToWorkspace(client->id, client->state.workspace);
    windowLayout_->setMinimized(client->id, client->state.minimized);
    if (client->state.maximized)
      windowLayout_->setMaximized(client->id, true);
  }



  std::vector<ClientWindow *> revealed;
  // A maximized window pushes the others off the screen, each by the nearer
  // side; these come back that way.
  std::unordered_set<ClientWindow *> returning;
  const auto pushDistance = [&](const ClientWindow &window) {
    const Rect place = window.layout.geometry;
    return place.center().x() >= area.center().x()
               ? output.width() - place.x()
               : -(place.x() + place.width());
  };
  std::unordered_map<int, WorkspaceLayoutSnapshot> snapshots;
  for (const auto &client : clients_) {
    auto snapshotIt = snapshots.find(client->state.workspace);
    if (snapshotIt == snapshots.end())
      snapshotIt =
          snapshots
              .emplace(client->state.workspace,
                       windowLayout_->snapshot(client->state.workspace))
              .first;
    const auto maximized = snapshotIt->second.maximizedWindow;
    if (!client->state.floating &&
        (client->state.mapped || client->layout.pending)) {


      bool next = maximized == static_cast<LayoutWindowId>(client->id);
      for (const auto &placement : snapshotIt->second.columns)
        if (placement.window == static_cast<LayoutWindowId>(client->id))
          next = next || placement.maximized;
      if (client->state.maximized != next) {
        client->state.maximized = next;
        setClientMaximizedHint(client.get(), next);
      }
    }

    //fullscreen
    const bool inMaximizedFamily =
        belongsToWindow(*client, clientById(static_cast<int>(maximized)), clients_);
    const bool wasHiddenByMaximize = client->layout.hiddenByMaximize;
    client->layout.hiddenByMaximize = windowHiddenByMaximize(
        *windowTemplate_, maximized, inMaximizedFamily, *client);
    const bool inFullscreenFamily =
        belongsToWindow(*client, fullscreenClient, clients_);
    // A fullscreen window that stepped aside for another stays in sight, full
    // size, under the active window (as in KDE).
    const bool besideFocus = belongsToWindow(*client, steppedAside, clients_);

    const bool unmanagedX11 = (client->x11 != nullptr) && client->utility;
    const bool visible =
        client->state.mapped && !client->state.minimized &&
        client->state.workspace == workspace_ &&
        (unmanagedX11 ||
         (!client->utility &&
          (fullscreenClient ? inFullscreenFamily
                            : besideFocus || !client->layout.hiddenByMaximize)));
    if (client->scene.tree) {
      // Dialogs of a shell panel go above it, in the top layer of all.
      auto &layers = d->layers();
      auto *targetLayer = unmanagedX11 || clientIsLayerDialog(client.get())
                              ? &layers.overlay
                          : fullscreenClient && inFullscreenFamily
                              ? &layers.fullscreen
                              : &layers.normal;
      if (client->scene.tree->parent() != targetLayer)
        client->scene.tree->reparent(*targetLayer);
      const bool wasVisible = client->scene.tree->enabled();
      // A window leaving with the previous workspace stays enabled until its
      // slide settles; SceneAnimation hides it then. Arranging again meanwhile
      // (focus changes do) must not cut the slide short.
      const bool slidingOut = windowAnimations_ &&
                              windowAnimations_->slidingOut(client->scene.tree.get());
      bool keepSliding = !visible && slidingOut && client->state.mapped;
      if (visible && slidingOut)
        windowAnimations_->returnHome(client->scene.tree.get());
      if (!visible && wasVisible && !slidingOut && client->state.mapped &&
          windowAnimations_ && !inOverview) {
        if (slide && client->state.workspace != workspace_)
          keepSliding = windowAnimations_->slideOut(
              client->scene.tree.get(), animationRectangle(client->layout.geometry),
              0, -slideDistance);
        else if (client->layout.hiddenByMaximize)
          keepSliding = windowAnimations_->slideOut(
              client->scene.tree.get(), animationRectangle(client->layout.geometry),
              pushDistance(*client), 0, SceneAnimation::Relayout::Maximize);
        else if (client->state.minimized)
          // Minimizing drops the window toward the dock.
          windowAnimations_->close(
              client->scene.tree.get(), &layers.animation, 0,
              std::max(WindowTuning::minimizeDropMinimum,
                       client->layout.geometry.height() /
                           WindowTuning::minimizeDropDivisor));
        else
          windowAnimations_->close(client->scene.tree.get(), &layers.animation);
      }
      if (visible && !wasVisible && client->layout.geometry.isValid()) {
        revealed.push_back(client.get());
        if (wasHiddenByMaximize && !client->layout.hiddenByMaximize)
          returning.insert(client.get());
      }
      if (!visible && windowAnimations_ && !keepSliding)
        windowAnimations_->cancel(client->scene.tree.get());
      client->scene.tree->setEnabled(visible || keepSliding);
    }

    if (!visible)
      continue;
    if (client.get() == fullscreenClient || client.get() == steppedAside) {
      configure(client.get(), fullscreenArea);
      continue;
    }
    if (client->state.floating)
      configure(client.get(), floatingGeometry(*client, area));
  }

  // Pending clients need their first size even when a rule sends them to a
  // different workspace, or an existing fullscreen window covers this one.
  std::vector<int> layoutWorkspaces{workspace_};
  for (const auto &client : clients_)
    if (client->layout.pending &&
        std::find(layoutWorkspaces.begin(), layoutWorkspaces.end(),
                  client->state.workspace) == layoutWorkspaces.end())
      layoutWorkspaces.push_back(client->state.workspace);
  std::vector<WindowPlacement> placements;
  for (const int workspace : layoutWorkspaces)
    for (auto &placement : windowLayout_->presentation(workspace, area))
      placements.push_back(std::move(placement));
  for (const auto &placement : placements) {
    auto *client = clientById(static_cast<int>(placement.window));
    if (!client || client == steppedAside || client->state.minimized ||
        placement.hiddenByMaximize ||
        (!client->layout.pending &&
         (fullscreenClient || client->state.workspace != workspace_)))
      continue;
    Rect place = placement.geometry;
    // Sized by a corner: held at the corner of its place it was not dragged
    // from (xdg edges: 1 top, 4 left), over the others or leaving room.
    if (client->layout.tileSize.isValid() && !placement.maximized &&
        !d->resizeFillsGaps) {
      const Size size = client->layout.tileSize.boundedTo(area.size());
      const auto edges = client->layout.tileSizeEdges;
      place = Rect(edges & 4u ? place.right() + 1 - size.width() : place.x(),
                   edges & 1u ? place.bottom() + 1 - size.height() : place.y(),
                   size.width(), size.height());
      place.moveLeft(std::clamp(place.x(), area.left(), area.right() - place.width() + 1));
      place.moveTop(std::clamp(place.y(), area.top(), area.bottom() - place.height() + 1));
    }
    configure(client, place);
  }

  if (windowAnimations_ && !inOverview)
    for (auto *client : revealed) {
      if (returning.contains(client))
        windowAnimations_->open(client->scene.tree.get(),
                                animationRectangle(client->layout.geometry),
                                pushDistance(*client), 0, false,
                                SceneAnimation::Relayout::Maximize);
      else if (slide)
        windowAnimations_->open(client->scene.tree.get(),
                                animationRectangle(client->layout.geometry), 0,
                                slideDistance, false);
      else
        windowAnimations_->open(client->scene.tree.get(),
                                animationRectangle(client->layout.geometry));
    }

  if (focused_ && focused_->scene.tree && focused_->state.mapped &&
      !focused_->state.minimized && focused_->state.workspace == workspace_)
    raiseWithDialogs(focused_);

  // Animations step on frames, and a move that starts where the window is
  // damages nothing: ask for the first frame, the motion asks for the rest.
  if (windowAnimations_ && windowAnimations_->activeCount() > 0)
    d->scheduleFrames();

  d->updateWindowEffects();
  publishWorkspaces();
  scheduleEvents(true);
}

void WaylandCompositor::publishWorkspaces() {
  if (!d || !d->workspaceProtocol)
    return;
  std::vector<kwx::wayland::OutputGlobal *> outputs;
  for (const auto &output : d->server->outputs())
    if (output->global())
      outputs.push_back(output->global());
  d->workspaceProtocol->update(workspaceCount(), workspace_, outputs);
}

} // namespace LunaDash
