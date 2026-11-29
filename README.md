<div align="center">
<a href="https://luyishan-4.github.io/LunaDash/"><img src="docs/brand/banner.svg" alt="LunaDash" width="880"></a>

### A desktop environment.

A Wayland desktop that brings everyday essentials together, with room to make it your own.<br>
**Our goal: a useful first login, without giving up customization.**

<p>
  <a href="#linux-distributions"><img src="https://img.shields.io/badge/status-development_preview-d3bfe6?style=flat-square" alt="Development preview"></a>
  <a href="https://github.com/LuYishan-4/LunaDash/actions/workflows/dev-ci.yml?query=branch%3Adev"><img src="https://github.com/LuYishan-4/LunaDash/actions/workflows/dev-ci.yml/badge.svg?branch=dev" alt="Build on dev"></a>
  <a href="https://github.com/LuYishan-4/LunaDash/pulls"><img src="https://img.shields.io/github/issues-pr/LuYishan-4/LunaDash?style=flat-square&amp;label=pull%20requests&amp;color=9ccbfb" alt="Open pull requests"></a>
  <a href="https://github.com/LuYishan-4/LunaDash/issues"><img src="https://img.shields.io/github/issues/LuYishan-4/LunaDash?style=flat-square&amp;color=d3bfe6" alt="Open issues"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0--only-9ccbfb?style=flat-square" alt="GPL-3.0-only license"></a>
</p>

<a id="linux-distributions"></a>

[![Arch Linux](https://img.shields.io/badge/Arch_Linux-1793d1?logo=arch-linux&logoColor=white&style=flat-square)](https://archlinux.org)
[![NixOS](https://img.shields.io/badge/NixOS-5277c3?logo=nixos&logoColor=white&style=flat-square)](docs/en/NIXOS.md)
[![Fedora](https://img.shields.io/badge/Fedora-51A2DA?logo=fedora&logoColor=white&style=flat-square)](https://fedoraproject.org)
[![Ubuntu](https://img.shields.io/badge/Ubuntu_Rolling-E95420?logo=ubuntu&logoColor=white&style=flat-square)](https://ubuntu.com)

</div>



https://github.com/user-attachments/assets/a837f678-54bf-4efb-9353-680556fa4cdb


## LunaDash

- **Everyday essentials, together.** A panel, a launcher that lists applications with their descriptions, a card-based dashboard, resizable settings center, notifications and LunaDash-styled file/portal pickers are part of the desktop.
- **A workspace that moves with you.** Tiles contained within one screen, groups of up to eight windows, Alt dragging, workspaces that grow and shrink with your windows, sliding workspace switches, an Alt+Tab box listing every window and a taskbar spanning all workspaces.
- **Make the defaults yours.** Change wallpaper, colors, spacing, shortcuts and default applications from Settings, and choose what right-clicking the desktop offers: built-in entries in your order, plus commands of your own (started without a shell).
- **Go further when you want.** Customize the Slint shell and use the local control interface for your own workflow.

Built with **C++20 · C11 · wlroots · OpenGL · Slint** (the shell runs on [SlintLu](https://github.com/LunaDashWM/SlintLu)). The current development version is **1.0.1a**. LunaDash is an active development preview, with Arch Linux as its primary platform.



<a id="install"></a>

## Install

**NixOS:** use the [flake and NixOS module](docs/en/NIXOS.md), with `programs.lunadash.enable = true`. Installation, updates and rollback use NixOS generations.

On Arch Linux, the guided installer fetches the source into `~/.cache/lunadash`
(falling back to a GitHub mirror), follows your locale for Traditional Chinese /
English and only asks for optional applications, the system locale and, without
a login manager, SDDM. Afterwards `lunadash update` rebuilds from the newest
source. Review the script before executing downloaded code. See the [English guide](docs/en/GUIDED_INSTALL.md)
or the [Traditional Chinese guide](docs/zh/GUIDED_INSTALL.md).

```bash
curl -fsSL --connect-timeout 10 https://raw.githubusercontent.com/LuYishan-4/LunaDash/dev/install.sh | bash
```

For developer/testing installs or other distributions, use the session
installer. It fetches the pinned LunaDash-Shell source automatically:

```sh
git clone --branch dev https://github.com/LuYishan-4/LunaDash.git
cd LunaDash
./scripts/install-session.sh
```


## Contribute

Help make the default experience useful and customization approachable. Bug reports, design feedback, documentation and code contributions are welcome.

Send contribution pull requests to **`dev`**. Same-repository `dev` → `main` promotion PRs are allowed. Use a clear title describing the change, and explain the user-visible result, the checks you actually ran, and whether the change affects default behavior or optional customization. Update the relevant **`docs/` documentation and website content**.

**Contribution PRs must not add, modify, delete, or rename files under `.github/workflows/`.** Website release pages and their index are generated from GitHub Releases during deployment; keep generated release files out of LunaDash-docs commits. Describe release impact in the PR body. See the [contribution guide](CONTRIBUTING.md) and [PR template](.github/pull_request_template.md).
