<div align="center">

<a href="https://luyishan-4.github.io/LunaDash/"><img src="docs/brand/icon.svg" alt="LunaDash" width="128"></a>
<br>
<h1>LunaDash</h1>

<p>A customizable Wayland Compositor</p>

[![Build on dev]][Workflow]
[![Open pull requests]][Pull Requests]
[![Open issues]][Issues]
[![GPL-3.0-only license]][License]


https://github.com/user-attachments/assets/7f989d41-9e49-4b36-95fc-84470d80edc2


https://github.com/user-attachments/assets/a7064ac8-eb0a-4235-840b-646a88a396dc


</div>

> [!WARNING]
> LunaDash is **still under active development** and not yet feature-complete. It hasn't been published to any package manager, so expect bugs and breaking changes, and use it at your own risk.
>
> Contributions are very welcome! See the [contributing guide][Contribute].

<div align="center">

<br>

**[<kbd>&ensp;<br>&ensp;Install&ensp;<br>&ensp;</kbd>][Install]**&ensp;
**[<kbd>&ensp;<br>&ensp;Documentation&ensp;<br>&ensp;</kbd>][Documentation]**&ensp;
**[<kbd>&ensp;<br>&ensp;Contribute&ensp;<br>&ensp;</kbd>][Contribute]**&ensp;
**[<kbd>&ensp;<br>&ensp;AI Policy&ensp;<br>&ensp;</kbd>][AI Policy]**

</div>

## Installation

The guided installer currently supports **Arch Linux x86_64**. Review the script before running downloaded code:

```sh
git clone --branch main https://github.com/LuYishan-4/LunaDash.git
cd LunaDash
./scripts/install-session.sh
```

For a checkout, run `./install.sh`; see the [documentation][Documentation] for development and distribution-specific guidance.

<div align="center">


</div>

## Special Thanks

**[wlroots]** — compositor library

**[niri]** — scrolling layout ideas

**[Sway]** — architectural design reference

## AI Policy

AI-assisted contributions are welcome. If AI tools generated or changed any part of a pull request, disclose the tools used, what they affected, and how you personally checked the result. Contributors remain responsible for every submitted change. Read the full [AI assistance disclosure][AI Policy] before contributing.

<!----------------------------------------------------------------------------->

[Workflow]: https://github.com/LuYishan-4/LunaDash/actions/workflows/dev-ci.yml?query=branch%3Adev
[Build on dev]: https://github.com/LuYishan-4/LunaDash/actions/workflows/dev-ci.yml/badge.svg?branch=dev
[Pull Requests]: https://github.com/LuYishan-4/LunaDash/pulls
[Open pull requests]: https://img.shields.io/github/issues-pr/LuYishan-4/LunaDash?style=flat-square&label=pull%20requests&color=9ccbfb
[Issues]: https://github.com/LuYishan-4/LunaDash/issues
[Open issues]: https://img.shields.io/github/issues/LuYishan-4/LunaDash?style=flat-square&color=d3bfe6
[License]: LICENSE
[GPL-3.0-only license]: https://img.shields.io/badge/license-GPL--3.0--only-9ccbfb?style=flat-square

[Install]: #installation
[Documentation]: docs/README.md
[Contribute]: CONTRIBUTING.md
[AI Policy]: CONTRIBUTING.md#ai-assistance-disclosure

[wlroots]: https://gitlab.freedesktop.org/wlroots/wlroots
[niri]: https://github.com/YaLTeR/niri
[Sway]: https://github.com/swaywm/sway
