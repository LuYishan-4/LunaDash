# LunaDash Compositor sources

This directory contains LunaDash's compositor source tree. It is built by the root Meson project together with shared configuration, core, desktop and shell APIs.

The compositor is not a standalone Meson project; its libraries are declared in `src/compositor/meson.build`. Edit and commit compositor changes in the root LunaDash repository, and validate them through its build and Wayland/runtime workflows.
