# LunaDash documentation

The user documentation and the website live in the LunaDash-docs repository. The Slint
shell lives in LunaDash-Shell, its runtime in SlintLu, and the display-server library in
KrakenWX. This page covers working on this repository.

## Build system

LunaDash builds with Meson, laid out like gamescope's:

```sh
meson setup build                 # downloads the subprojects on first use
meson compile -C build
meson install -C build            # DESTDIR=... or --destdir for a staged install
```

| Path | What it holds |
| --- | --- |
| `meson.build` | project settings, dependencies, the shell choice, and the programs (`lunadash-compositor`, `lunadashctl`, `xdg-desktop-portal-lunadash`), which the build tree keeps side by side like the install's `bin` |
| `meson.options` | `session` (`wayland` or `x11`), `shell` (`bundled`, `system`, `none`) and `slintlu` (build SlintLu with cargo; off by default, so no Rust is compiled) |
| `src/meson.build` and `src/<domain>/meson.build` | one static library per module with a `lunadash_<module>_dep`; domains build in dependency order: core, config, compositor |
| `data/meson.build`, `scripts/meson.build` | installed data, session files and helper scripts |
| `subprojects/*.wrap` | dependencies: KrakenWX, LunaDash-Shell and SlintLu (their main branch) and nlohmann_json and toml++ (fallbacks when the system has none) |
| `subprojects/packagefiles/` | Meson builds overlaid on LunaDash-Shell (install rules) and SlintLu (cargo) |

A new source file is listed in its module's `meson.build`; `scripts/check-source-layout.py` fails when one is missing. Nothing is pinned: `scripts/fetch-subprojects.sh` (or `meson subprojects update --reset`) brings the Git subprojects to their newest main. To work on KrakenWX alongside LunaDash, replace `subprojects/krakenwx` with a checkout of your own (a symlink works); Meson uses whatever is there. Without access to GitHub, `scripts/fetch-subprojects.sh` fetches the Git subprojects through the mirrors in `LUNADASH_GIT_MIRRORS` before `meson setup`. `-Dsession=x11` builds the X11 session (the compositing window manager of an X display) instead of the Wayland compositor.
