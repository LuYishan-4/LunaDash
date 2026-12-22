#pragma once

#include "compositor/layout/WindowLayout.hpp"

#include <memory>

namespace LunaDash {

// The tiling template: each workspace is a tree of splits (dwindle). A new
// window splits the focused one along its longer side, and a closed window's
// place goes back to its sibling, so the windows always fill the screen,
// however many there are. Dropping a window onto another splits that one on
// the side it was dropped; dragging the gap between two windows moves the
// split between them.
//
// Actions (see the tiling template): focus-direction, move-direction, swap,
// split-into, insert-beside, insert-column, toggle-split, split-ratio and
// resize-edges.
class DwindleLayout final : public WindowLayout {
public:
  DwindleLayout();
  ~DwindleLayout() override;
  DwindleLayout &operator=(const DwindleLayout &) = delete;

  std::unique_ptr<WindowLayout> clone() const override;
  void configure(const Json &settings) override;
  bool insert(LayoutWorkspaceId workspace, LayoutWindowId window,
              Size preferredSize = {}) override;
  bool remove(LayoutWindowId window) override;
  bool setMinimized(LayoutWindowId window, bool minimized) override;
  bool setMaximized(LayoutWindowId window, bool maximized) override;
  bool moveToWorkspace(LayoutWindowId window,
                       LayoutWorkspaceId workspace) override;
  void removeWorkspace(LayoutWorkspaceId workspace) override;
  bool focus(LayoutWindowId window) override;
  bool performAction(const std::string &action, const Json &payload) override;

  // The tree's places; a maximized window keeps its place here.
  std::vector<WindowPlacement> layout(LayoutWorkspaceId workspace,
                                      Rect area) override;
  // As shown: a maximized window covers the area, over the others.
  std::vector<WindowPlacement> presentation(LayoutWorkspaceId workspace,
                                            Rect area) override;
  WorkspaceLayoutSnapshot snapshot(LayoutWorkspaceId workspace) const override;

private:
  DwindleLayout(const DwindleLayout &other);

  class Impl;
  std::unique_ptr<Impl> d;
};

} // namespace LunaDash
