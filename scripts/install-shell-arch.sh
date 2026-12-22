#!/usr/bin/env bash
# Builds and installs the LunaDash shell and SlintLu as Arch packages, from
# LunaDash-Shell's main as it is now (its packaging/arch). install.sh and
# install-session.sh run it for the full desktop; install-compositor.sh does not.
#
# Usage: install-shell-arch.sh [--dry-run] [--noconfirm]
# LUNADASH_ELEVATE names the command that installs the packages (default: sudo).
set -euo pipefail

project_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
dry_run=false
noconfirm=()
for argument in "$@"; do
    case $argument in
        --dry-run) dry_run=true ;;
        --noconfirm) noconfirm=(--noconfirm) ;;
        *) printf 'Unknown option: %s\n' "$argument" >&2; exit 2 ;;
    esac
done
checkout=${XDG_CACHE_HOME:-$HOME/.cache}/lunadash/shell
read -ra elevate <<< "${LUNADASH_ELEVATE:-sudo}"

if $dry_run; then
    printf '+ Fetch LunaDash-Shell main into %s\n' "$checkout"
    printf '+ makepkg --syncdeps --force in its packaging/arch (lunadash-shell, slintlu); pacman -U\n'
    exit 0
fi
bash "$project_dir/scripts/fetch-git.sh" lunadash-shell \
    https://github.com/LunaDashWM/LunaDash-Shell.git "$checkout" main
cd -- "$checkout/packaging/arch"
makepkg --syncdeps --force "${noconfirm[@]}"
mapfile -t packages < <(makepkg --packagelist)
((${#packages[@]})) || { echo 'makepkg produced no packages.' >&2; exit 1; }
for package in "${packages[@]}"; do
    [[ -f $package ]] || { printf 'Built package is missing: %s\n' "$package" >&2; exit 1; }
done
# Not --needed: an update rebuilds the same version from newer source.
"${elevate[@]}" pacman -U --noconfirm -- "${packages[@]}"
