# LunaDash documentation

Technical documentation is organized by language.

- [English](en/README.md)
- [Traditional Chinese](zh/README.md)

Shared screenshots and branding remain in `docs/image/` and `docs/brand/`. README translations remain in `docs/readme/`.

The language directories are the canonical locations for new documentation links. The website source lives only in LunaDash-docs; the Slint shell source lives only in LunaDash-Shell and its runtime in SlintLu. LunaDash records the selected commits in `packaging/shell-revision` and `packaging/slintlu-revision` and does not contain their source. KrakenWX, the display-server library replacing wlroots, is pinned the same way in `packaging/krakenwx-revision`; CMake fetches it, or takes a checkout from `scripts/fetch-krakenwx.sh` through `-DFETCHCONTENT_SOURCE_DIR_KRAKENWX`. `-DLUDASH_SESSION=wayland` (the default) or `-DLUDASH_SESSION=x11` chooses the session to build, like KDE's Wayland and X11 sessions: a Wayland compositor, or the compositing window manager of an X11 session. `-DLUDASH_BUILD_TESTS=ON` builds the tests; `ctest` runs them headless in a private `XDG_RUNTIME_DIR` under the build tree, the X11 session's on a private rootful Xwayland. The older Markdown paths directly under `docs/` remain small compatibility forwarding pages so existing external links continue to work. The canonical document text lives only in the language directories.

## Current development documentation

The documentation tracks the `dev` branch and current **1.0.2a** behavior, including the wlroots compositor, redesigned Dashboard/Settings surfaces, LunaDash-styled portal pickers, bounded tiling and optional stacking layout, Plugin SDK 2, wallpaper-layer desktop widgets, media/MPRIS support, DDC/CI display controls, region capture, and on-demand XWayland helpers.

When behavior changes, update the matching English and Traditional Chinese document together. Website changes are committed to LunaDash-docs and run through that repository's CI; the root Pages workflow fetches its current `main` branch at deployment time.
