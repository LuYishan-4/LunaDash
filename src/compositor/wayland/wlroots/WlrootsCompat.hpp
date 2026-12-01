#pragma once

#include "compositor/wayland/wlroots/WlrootsHeaders.hpp"

namespace LunaDash::WlrootsCompat {



inline int nestedModeRefresh(wlr_output *output, int fallbackMilliHz) {
  if (!output)
    return fallbackMilliHz;
#if LUDASH_WLR_HAS_X11_BACKEND
  if (wlr_output_is_x11(output))
    return 0;
#endif
#if LUDASH_WLR_HAS_WAYLAND_BACKEND
  if (wlr_output_is_wl(output))
    return 0;
#endif
  return fallbackMilliHz;
}



inline void notifyPointerAxis(wlr_seat *seat,
                              const wlr_pointer_axis_event *event) {
#if WLR_VERSION_MINOR < 18
  wlr_seat_pointer_notify_axis(seat, event->time_msec, event->orientation,
                               event->delta, event->delta_discrete,
                               event->source);
#else
  wlr_seat_pointer_notify_axis(seat, event->time_msec, event->orientation,
                               event->delta, event->delta_discrete,
                               event->source, event->relative_direction);
#endif
}

inline bool buttonPressed(const wlr_pointer_button_event *event) {
#if WLR_VERSION_MINOR < 18
  return event->state == WLR_BUTTON_PRESSED;
#else
  return event->state == WL_POINTER_BUTTON_STATE_PRESSED;
#endif
}

inline bool verticalAxis(const wlr_pointer_axis_event *event) {
#if WLR_VERSION_MINOR < 18
  return event->orientation == WLR_AXIS_ORIENTATION_VERTICAL;
#else
  return event->orientation == WL_POINTER_AXIS_VERTICAL_SCROLL;
#endif
}

// Fingers on a touchpad.
inline bool fingerAxis(const wlr_pointer_axis_event *event) {
#if WLR_VERSION_MINOR < 18
  return event->source == WLR_AXIS_SOURCE_FINGER;
#else
  return event->source == WL_POINTER_AXIS_SOURCE_FINGER;
#endif
}

inline wl_signal *newInputMethodSignal(wlr_input_method_manager_v2 *manager) {
#if WLR_VERSION_MINOR < 20
  return &manager->events.input_method;
#else
  return &manager->events.new_input_method;
#endif
}

inline wl_signal *newTextInputSignal(wlr_text_input_manager_v3 *manager) {
#if WLR_VERSION_MINOR < 20
  return &manager->events.text_input;
#else
  return &manager->events.new_text_input;
#endif
}

inline void setXWaylandMaximized(wlr_xwayland_surface *surface,
                                  bool maximized) {
#if LUDASH_WLR_HAS_XWAYLAND
#if WLR_VERSION_MINOR >= 19
  wlr_xwayland_surface_set_maximized(surface, maximized, maximized);
#else
  wlr_xwayland_surface_set_maximized(surface, maximized);
#endif
#else
  (void)surface;
  (void)maximized;
#endif
}

inline wl_signal *xdgToplevelDestroySignal(wlr_xdg_surface *surface,
                                           wlr_xdg_toplevel *toplevel) {
#if WLR_VERSION_MINOR < 18
  (void)toplevel;
  return &surface->events.destroy;
#else
  (void)surface;
  return &toplevel->events.destroy;
#endif
}

inline void destroyRuntimeObjects(wlr_cursor *cursor, wlr_allocator *allocator,
                                  wlr_renderer *renderer,
                                  wlr_backend *backend) {
#if WLR_VERSION_MINOR < 18
  (void)cursor;
  (void)allocator;
  (void)renderer;
  (void)backend;
#else
  if (cursor){
    wlr_cursor_destroy(cursor);
    cursor = nullptr;
  }
  if (allocator){
    wlr_allocator_destroy(allocator);
    allocator = nullptr;
  }
  if (renderer){
    wlr_renderer_destroy(renderer);
    renderer = nullptr;
  }
  if (backend){
    wlr_backend_destroy(backend);
    backend = nullptr;
  }
#endif
}


inline int expectedSeatProtocolVersion() {
#if WLR_VERSION_MINOR < 20
  return 8;
#else
  return 9;
#endif
}

inline constexpr int dataDeviceProtocolVersion = 3;

} // namespace LunaDash::WlrootsCompat
