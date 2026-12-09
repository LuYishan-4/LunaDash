#!/usr/bin/env bash
# Install LunaDash build/runtime dependencies from the current distribution.
set -euo pipefail

dry_run=false
usage() {
    cat <<'EOF'
Usage: ./scripts/install-dependencies.sh [--dry-run]

Supported package managers:
  pacman        Arch Linux and derivatives
  apt-get       Debian / Ubuntu and derivatives
  dnf           Fedora / RHEL-family derivatives
  zypper        openSUSE Tumbleweed / Slowroll / Leap
  apk           Alpine Linux
  xbps-install  Void Linux
  emerge        Gentoo Linux

If none of these package managers exists, the script enters generic validation
mode and accepts an already-provisioned CMake/Ninja/Rust/Wayland toolchain.

The script installs only packages from enabled distribution repositories. It does
not add third-party repositories. On Arch it also upgrades the whole system, because
Arch does not support partial upgrades. LunaDash itself does not use Qt. Nautilus is the
default file manager. Fcitx 5 is supported but not installed: LunaDash starts it
with the session once it is.
EOF
}
while (($#)); do
    case "$1" in
        --dry-run) dry_run=true ;;
        --help|-h) usage; exit 0 ;;
        *) printf 'Unknown option: %s\n' "$1" >&2; usage >&2; exit 2 ;;
    esac
    shift
done

if [[ -e /etc/NIXOS ]]; then
    echo 'On NixOS, import the LunaDash flake module and enable programs.lunadash.enable. See docs/en/NIXOS.md.' >&2
    exit 2
fi

if ((EUID == 0)); then
    if [[ ${LUDASH_ALLOW_ROOT_DEPS:-0} != 1 ]]; then
        echo 'Run as a normal user; privilege elevation is requested only for package installation.' >&2
        exit 1
    fi
    elevate=()
elif command -v sudo >/dev/null 2>&1; then
    elevate=(sudo)
elif command -v doas >/dev/null 2>&1; then
    elevate=(doas)
else
    elevate=()
fi

run() {
    printf '+ '; printf '%q ' "$@"; printf '\n'
    if ! $dry_run; then "$@"; fi
}

manager='generic'
if command -v pacman >/dev/null 2>&1; then manager=pacman
elif command -v apt-get >/dev/null 2>&1; then manager=apt
elif command -v dnf >/dev/null 2>&1; then manager=dnf
elif command -v zypper >/dev/null 2>&1; then manager=zypper
elif command -v apk >/dev/null 2>&1; then manager=apk
elif command -v xbps-install >/dev/null 2>&1; then manager=xbps
elif command -v emerge >/dev/null 2>&1; then manager=emerge
fi

if [[ $manager != generic && ${#elevate[@]} -eq 0 && $EUID -ne 0 ]]; then
    echo 'sudo or doas is required to install system packages.' >&2
    exit 1
fi

case "$manager" in
    pacman)
        pacman_options=(--needed)
        if [[ ${LUDASH_ALLOW_ROOT_DEPS:-0} == 1 ]]; then
            pacman_options+=(--noconfirm)
        fi
        # PulseAudio serves as well, and conflicts with pipewire-pulse.
        pulse_server=()
        if ! pacman -T pulse-native-provider >/dev/null; then
            pulse_server=(pipewire-pulse)
        fi
        # Partial upgrades break packages tied to one version, such as PipeWire's.
        run "${elevate[@]}" pacman -Syu "${pacman_options[@]}" \
            base-devel cmake ninja git python pkgconf rust gdk-pixbuf2 fontconfig \
            libglvnd mesa vulkan-headers vulkan-icd-loader wayland wayland-protocols libinput libxkbcommon curl \
            systemd glib2 ffmpeg \
            shaderc libdisplay-info libxcvt seatd libdrm pixman libxcb xorg-xwayland \
            shared-mime-info xdg-utils nautilus kitty grim slurp wl-clipboard wtype brightnessctl ddcutil \
            xdg-desktop-portal xdg-desktop-portal-gtk xdg-desktop-portal-wlr pipewire "${pulse_server[@]}" \
            networkmanager nm-connection-editor \
            libpulse wireplumber pavucontrol bluez blueman accountsservice gnome-keyring \
            pciutils hwdata udisks2 power-profiles-daemon
        wlroots_package=wlroots0.20
        if ! pacman -Si "$wlroots_package" >/dev/null 2>&1; then
            wlroots_package=wlroots
        fi
        run "${elevate[@]}" pacman -S "${pacman_options[@]}" "$wlroots_package"
        ;;
    apt)
        run "${elevate[@]}" apt-get update
        wlroots_package=''
        for candidate in libwlroots-0.20-dev libwlroots-0.19-dev libwlroots-0.18-dev libwlroots-dev; do
            if apt-cache show "$candidate" >/dev/null 2>&1; then
                wlroots_package=$candidate
                break
            fi
        done
        if [[ -z $wlroots_package ]]; then
            echo 'No supported wlroots development package (>= 0.17) is available.' >&2
            exit 1
        fi
        run "${elevate[@]}" env DEBIAN_FRONTEND=noninteractive apt-get install -y \
            build-essential cmake ninja-build git python3 pkg-config rustc cargo \
            libgl-dev libegl-dev libvulkan-dev libwayland-dev wayland-protocols libinput-dev libgdk-pixbuf-2.0-dev \
            libxkbcommon-dev libudev-dev libglib2.0-dev curl libfontconfig1-dev libpam0g-dev \
            "$wlroots_package" \
            glslc libshaderc-dev libdisplay-info-dev libxcvt-dev libseat-dev libgbm-dev libdrm-dev \
            libgles-dev libpixman-1-dev libxkbcommon-x11-dev libxcb1-dev libxcb-composite0-dev \
            libxcb-damage0-dev libxcb-dri3-dev libxcb-present-dev libxcb-randr0-dev \
            libxcb-shape0-dev libxcb-sync-dev libxcb-xfixes0-dev libxcb-xinput-dev libxcb-xkb-dev \
            xwayland \
            shared-mime-info xdg-utils nautilus kitty fish grim slurp wl-clipboard wtype brightnessctl ddcutil \
            xdg-desktop-portal xdg-desktop-portal-gtk xdg-desktop-portal-wlr pipewire \
            pulseaudio-utils
        ;;
    dnf)
        run "${elevate[@]}" dnf install -y \
            gcc gcc-c++ cmake ninja-build git python3 pkgconf-pkg-config rust cargo gdk-pixbuf2-devel \
            mesa-libGL-devel mesa-libEGL-devel vulkan-headers vulkan-loader-devel wayland-devel wayland-protocols-devel libinput-devel \
            libxkbcommon-devel systemd-devel glib2-devel curl fontconfig-devel pam-devel \
            wlroots-devel \
            glslc libshaderc-devel libdisplay-info-devel libxcvt-devel libseat-devel mesa-libgbm-devel \
            libdrm-devel pixman-devel libxcb-devel libxkbcommon-x11-devel xorg-x11-server-Xwayland \
            shared-mime-info xdg-utils nautilus kitty fish grim slurp wl-clipboard brightnessctl ddcutil \
            xdg-desktop-portal xdg-desktop-portal-gtk xdg-desktop-portal-wlr pipewire \
            pulseaudio-utils dbus-daemon
        ;;
    zypper)
        # GitHub-hosted openSUSE containers occasionally ship the official
        # download.opensuse.org repositories with plain HTTP, which is rejected
        # by some CI egress proxies. Upgrade only that official host to HTTPS.
        for repo_file in /etc/zypp/repos.d/*.repo; do
            [[ -f $repo_file ]] || continue
            if grep -q 'http://download\.opensuse\.org/' "$repo_file"; then
                run "${elevate[@]}" sed -i                     's#http://download\.opensuse\.org/#https://download.opensuse.org/#g'                     "$repo_file"
            fi
        done
        run "${elevate[@]}" zypper --non-interactive refresh
        run "${elevate[@]}" zypper --non-interactive install \
            gcc gcc-c++ cmake ninja git python3 pkg-config rust cargo \
            Mesa-libGL-devel Mesa-libEGL-devel vulkan-devel wayland-devel wayland-protocols-devel libinput-devel \
            libxkbcommon-devel systemd-devel glib2-devel curl fontconfig-devel pam-devel \
            wlroots-devel gdk-pixbuf-devel \
            shaderc shaderc-devel libdisplay-info-devel libxcvt-devel seatd-devel libgbm-devel \
            libdrm-devel libpixman-1-0-devel libxcb-devel libxkbcommon-x11-devel xwayland \
            shared-mime-info xdg-utils nautilus kitty fish grim slurp wl-clipboard brightnessctl ddcutil \
            xdg-desktop-portal xdg-desktop-portal-gtk xdg-desktop-portal-wlr pipewire \
            pulseaudio-utils
        ;;
    apk)
        run "${elevate[@]}" apk add \
            build-base cmake ninja git python3 pkgconf rust cargo mesa-dev vulkan-headers vulkan-loader-dev \
            wayland-dev wayland-protocols libinput-dev libxkbcommon-dev eudev-dev curl fontconfig-dev \
            glib-dev linux-pam-dev wlroots-dev gdk-pixbuf-dev \
            shaderc shaderc-dev libdisplay-info-dev libxcvt-dev libseat-dev libdrm-dev pixman-dev \
            libxcb-dev xwayland \
            shared-mime-info xdg-utils nautilus kitty fish grim slurp wl-clipboard brightnessctl ddcutil \
            xdg-desktop-portal xdg-desktop-portal-gtk xdg-desktop-portal-wlr pipewire \
            pulseaudio-utils
        ;;
    xbps)
        run "${elevate[@]}" xbps-install -Sy \
            base-devel cmake ninja git python3 pkg-config rust cargo MesaLib-devel \
            wayland-devel wayland-protocols libinput-devel libxkbcommon-devel \
            eudev-libudev-devel glib-devel curl fontconfig-devel wlroots-devel \
            shaderc libshaderc-devel libdisplay-info-devel libxcvt-devel libseat-devel libdrm-devel \
            pixman-devel libxcb-devel xorg-server-xwayland \
            gdk-pixbuf-devel shared-mime-info xdg-utils nautilus kitty fish grim slurp wl-clipboard brightnessctl ddcutil \
            xdg-desktop-portal xdg-desktop-portal-gtk xdg-desktop-portal-wlr pipewire \
            pulseaudio-utils
        ;;
    emerge)
        run "${elevate[@]}" emerge --noreplace \
            dev-build/cmake app-alternatives/ninja virtual/pkgconfig dev-vcs/git dev-lang/python dev-lang/rust dev-lang/cargo \
            media-libs/mesa dev-libs/wayland dev-libs/wayland-protocols \
            dev-libs/libinput x11-libs/libxkbcommon virtual/udev dev-libs/glib net-misc/curl media-libs/fontconfig \
            gui-libs/wlroots x11-libs/gdk-pixbuf \
            media-libs/shaderc media-libs/libdisplay-info x11-libs/libxcvt sys-auth/seatd x11-libs/libdrm \
            x11-libs/pixman x11-libs/libxcb x11-base/xwayland \
            sys-apps/xdg-desktop-portal sys-apps/xdg-desktop-portal-gtk gui-libs/xdg-desktop-portal-wlr media-video/pipewire gui-apps/grim gui-apps/slurp gui-apps/wl-clipboard app-misc/brightnessctl app-misc/ddcutil x11-misc/shared-mime-info x11-misc/xdg-utils app-shells/fish x11-terms/kitty gnome-base/nautilus
        ;;
    generic)
        missing=()
        for tool in cmake ninja pkg-config git python3 c++; do
            command -v "$tool" >/dev/null 2>&1 || missing+=("$tool")
        done
        pkg-config --exists egl || missing+=("EGL development files (egl.pc)")
        pkg-config --exists fontconfig || missing+=("Fontconfig development files (fontconfig.pc)")
        pkg-config --exists gdk-pixbuf-2.0 || missing+=("GdkPixbuf development files (gdk-pixbuf-2.0.pc)")
        if ((${#missing[@]})); then
            printf 'Generic Linux mode: missing required build dependencies: %s\n' "${missing[*]}" >&2
            cat >&2 <<'EOF'
Install a C++20 compiler, CMake >= 3.21, Ninja, Python 3, pkg-config, Rust/Cargo >= 1.92, wlroots >= 0.17,
GdkPixbuf, Fontconfig, EGL and GL
development headers, Wayland development headers, libinput, libxkbcommon, udev
development headers, GLib, curl, KrakenWX's dependencies (shaderc with glslc,
libdisplay-info, libxcvt, libseat, gbm, libdrm, pixman, xcb with its composite,
damage, dri3, present, randr, shape, sync, xfixes, xinput and xkb extensions,
xkbcommon-x11, Xwayland),
shared-mime-info, Nautilus, Kitty and Fish; then rerun the installer.
EOF
            exit 1
        fi
        echo 'Generic Linux mode: package installation skipped; existing toolchain will be validated by CMake.'
        ;;
esac

if $dry_run; then
    echo "Dry run complete for package manager: $manager"
    exit 0
fi

if ! command -v cargo >/dev/null 2>&1; then
    cat <<'EOF'

Build dependencies are ready, but cargo (Rust) was not found. LunaDash builds Slint and
SlintLu, the runtime of its shell, from source; install Rust 1.92 or newer
(https://rustup.rs) before building.
EOF
else
    printf 'Dependencies ready (%s); Rust: %s\n' "$manager" "$(cargo --version)"
fi
