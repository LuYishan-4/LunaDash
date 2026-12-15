# LunaDash documentation

Technical documentation is organized by language.

- [English](en/README.md)
- [Traditional Chinese](zh/README.md)

Shared screenshots and branding remain in `docs/image/` and `docs/brand/`. README translations remain in `docs/readme/`.

The language directories are the canonical locations for new documentation links. The website source lives only in LunaDash-docs; the Slint shell source lives only in LunaDash-Shell and its runtime in SlintLu. The older Markdown paths directly under `docs/` remain small compatibility forwarding pages so existing external links continue to work. The canonical document text lives only in the language directories.

## Build system

LunaDash builds with Meson, laid out like gamescope's:

```sh
meson setup build                 # downloads the pinned subprojects on first use
meson compile -C build
meson install -C build            # DESTDIR=... or --destdir for a staged install
```

| Path | What it holds |
| --- | --- |
| `meson.build` | project settings, dependencies, the shell choice, and the programs (`lunadash-compositor`, `lunadashctl`, `xdg-desktop-portal-lunadash`), which the build tree keeps side by side like the install's `bin` |
| `meson.options` | `session` (`wayland` or `x11`), `shell` (`bundled`, `system`, `none`) and `slintlu` (build SlintLu with cargo; off by default, so no Rust is compiled) |
| `src/meson.build` and `src/<domain>/meson.build` | one static library per module with a `ludash_<module>_dep`; domains build in dependency order: core, config, compositor |
| `data/meson.build`, `scripts/meson.build` | installed data, session files and helper scripts |
| `subprojects/*.wrap` | pinned dependencies: KrakenWX, LunaDash-Shell and SlintLu (Git revisions) and nlohmann_json and toml++ (fallbacks when the system has none) |
| `subprojects/packagefiles/` | Meson builds overlaid on LunaDash-Shell (install rules) and SlintLu (cargo) |

A new source file is listed in its module's `meson.build`; `scripts/check-source-layout.py` fails when one is missing. To move a pin, change `revision` in its wrap and run `meson subprojects update --reset`. To work on KrakenWX alongside LunaDash, replace `subprojects/krakenwx` with a checkout of your own (a symlink works); Meson uses whatever is there. Without access to GitHub, `scripts/fetch-subprojects.sh` fetches the Git subprojects through the mirrors in `LUNADASH_GIT_MIRRORS` before `meson setup`. `-Dsession=x11` builds the X11 session (the compositing window manager of an X display) instead of the Wayland compositor.

## Current development documentation

The documentation tracks the `dev` branch and current **1.0.2a** behavior, including the wlroots compositor, redesigned Dashboard/Settings surfaces, LunaDash-styled portal pickers, bounded tiling and optional stacking layout, Plugin SDK 2, wallpaper-layer desktop widgets, media/MPRIS support, DDC/CI display controls, region capture, and on-demand XWayland helpers.

When behavior changes, update the matching English and Traditional Chinese document together. Website changes are committed to LunaDash-docs and run through that repository's CI; the root Pages workflow fetches its current `main` branch at deployment time.
