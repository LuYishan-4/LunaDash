#!/usr/bin/env bash
# Build/install LunaDash and optionally set up greetd with tuigreet as the login screen.
set -euo pipefail

project_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
enable_greetd=false
autologin=""
dry_run=false
skip_deps=false
non_interactive=false
[[ ${LUDASH_UPDATE_MODE:-0} == 1 ]] && non_interactive=true
build_dir=${LUDASH_BUILD_DIR:-"$project_dir/build-install"}
progress_file=${LUDASH_INSTALL_PROGRESS_FILE:-}
guide_mode=auto
setup_apps=''
setup_author=false
setup_requested=false
# Desktop shell for LunaDash sessions (config.toml): lunadash, custom or none.
shell_choice=''
shell_command=''
# Keep first-install choices separate from the established update/build path.
source "$project_dir/scripts/setup-guide.sh"

report_progress() {
    local progress=$1 stage=$2 message=$3
    [[ -n $progress_file ]] || return 0
    local tmp="${progress_file}.tmp"
    printf '%s|%s|%s\n' "$progress" "$stage" "$message" > "$tmp"
    mv -f "$tmp" "$progress_file"
}

usage() {
    cat <<'EOF'
Usage: ./scripts/install-session.sh [--guided|--skip-guide] [--apps GROUPS]
       [--author-config] [--shell lunadash|custom|none]
       [--shell-command CMD] [--enable-greetd] [--autologin USER]
       [--skip-deps] [--non-interactive] [--dry-run]

Supported installation paths:
  Arch Linux / derivatives      makepkg + pacman package installation
  Debian / Ubuntu derivatives   standard CMake system installation
  Fedora derivatives            standard CMake system installation
  openSUSE family               standard CMake system installation
  Alpine Linux                  apk dependencies + standard CMake install
  Void Linux                    xbps dependencies + standard CMake install
  Gentoo Linux                  emerge dependencies + standard CMake install
  Other Linux distributions     existing toolchain + standard CMake install

Options:
  --guided       Show the first-install guide again (requires a terminal).
                  Opens automatically for a new interactive installation.
  --skip-guide   Keep the direct core installation path without questions.
  --apps GROUPS  Optional Arch packages; comma-separated basics, desktop, media,
                  office, development, fonts, input, or none. See data/setup/README.md.
  --author-config
                  Seed editable, portable Kitty/Fish/Starship/Fastfetch templates
                  inspired by the author's settings. Existing files are preserved.
  --shell MODE    Desktop shell for LunaDash sessions, like Hyprland's exec-once:
                  lunadash (the LunaDash shell, default), custom (your own bar or
                  shell, see --shell-command) or none. Written to
                  ~/.config/LunaDash/config.toml; other keys there are kept.
                  With custom or none the CMake path skips the LunaDash shell and
                  SlintLu; the Arch package always contains them.
  --shell-command CMD
                  The custom shell's command line, for example 'waybar'.
  --enable-greetd Install/enable greetd with tuigreet as the login screen on systemd
                  systems; never restart a desktop. A greeter greetd already starts,
                  other than its default agreety, is kept.
  --autologin USER
                  Opt into passwordless login into LunaDash for this user on boot.
                  Requires --enable-greetd. Existing auto-login config is preserved.
  --skip-deps     Do not invoke scripts/install-dependencies.sh.
  --non-interactive
                  Accept package confirmation prompts and never read terminal input.
                  Requires --skip-deps; cannot configure the login screen.
                  Administrator authorization is still required.
  --dry-run       Print commands without building or modifying the system.

Run as your normal user. Privilege elevation is requested only for package/system
installation. LunaDash is a development preview; physical GPU/seat/VT support is
still less tested than nested sessions.
EOF
}

while (($#)); do
    case "$1" in
        --enable-greetd) enable_greetd=true ;;
        --autologin)
            (($# >= 2)) && [[ -n $2 ]] || { usage >&2; exit 2; }
            autologin=$2
            shift
            ;;
        --skip-deps) skip_deps=true ;;
        --guided) guide_mode=always ;;
        --skip-guide) guide_mode=never ;;
        --apps)
            (($# >= 2)) && [[ -n $2 ]] || { usage >&2; exit 2; }
            setup_apps=$2
            setup_requested=true
            shift
            ;;
        --author-config) setup_author=true; setup_requested=true ;;
        --shell)
            (($# >= 2)) && [[ $2 == lunadash || $2 == custom || $2 == none ]] || { usage >&2; exit 2; }
            shell_choice=$2
            shift
            ;;
        --shell-command)
            (($# >= 2)) && [[ -n $2 ]] || { usage >&2; exit 2; }
            shell_command=$2
            shift
            ;;
        --non-interactive) non_interactive=true ;;
        --dry-run) dry_run=true ;;
        --help|-h) usage; exit 0 ;;
        *) printf 'Unknown option: %s\n' "$1" >&2; usage >&2; exit 2 ;;
    esac
    shift
done

if $non_interactive && { ! $skip_deps || $enable_greetd || [[ -n $autologin ]]; }; then
    echo 'Non-interactive updates require --skip-deps and cannot configure the display manager.' >&2
    exit 2
fi
if $non_interactive && { [[ $guide_mode == always ]] || $setup_requested; }; then
    echo 'First-install choices are unavailable during non-interactive updates.' >&2
    exit 2
fi

if [[ -n $shell_command && $shell_choice != custom ]]; then
    echo '--shell-command needs --shell custom.' >&2
    exit 2
fi
if [[ $shell_choice == custom && -z $shell_command ]]; then
    echo '--shell custom needs --shell-command.' >&2
    exit 2
fi

if [[ -e /etc/NIXOS ]]; then
    echo 'On NixOS, import the LunaDash flake module and enable programs.lunadash.enable. See docs/en/NIXOS.md.' >&2
    exit 2
fi

if ((EUID == 0)); then
    echo 'Run as a normal user; build/package tools must not run as root.' >&2
    exit 1
fi

if [[ ${LUDASH_PREFER_PKEXEC:-0} == 1 ]]; then
    command -v pkexec >/dev/null 2>&1 || {
        echo 'pkexec is required for graphical LunaDash updates.' >&2
        exit 1
    }
    elevate=(pkexec --disable-internal-agent)
elif command -v sudo >/dev/null 2>&1; then
    elevate=(sudo)
    $non_interactive && elevate+=(-n)
elif command -v doas >/dev/null 2>&1; then
    elevate=(doas)
    $non_interactive && elevate+=(-n)
else
    echo 'sudo, doas, or graphical pkexec elevation is required for system installation.' >&2
    exit 1
fi

package_manager='generic'
if command -v pacman >/dev/null 2>&1; then package_manager='pacman'
elif command -v apt-get >/dev/null 2>&1; then package_manager='apt'
elif command -v dnf >/dev/null 2>&1; then package_manager='dnf'
elif command -v zypper >/dev/null 2>&1; then package_manager='zypper'
elif command -v apk >/dev/null 2>&1; then package_manager='apk'
elif command -v xbps-install >/dev/null 2>&1; then package_manager='xbps'
elif command -v emerge >/dev/null 2>&1; then package_manager='emerge'
fi

setup_choose
setup_validate

if [[ -n $autologin ]]; then
    if ! $enable_greetd; then
        echo '--autologin requires --enable-greetd.' >&2
        exit 2
    fi
    if [[ ! $autologin =~ ^[a-z_][a-z0-9_-]*[$]?$ ]] ||
       ! id "$autologin" >/dev/null 2>&1 || [[ $(id -u "$autologin") == 0 ]]; then
        echo 'Auto-login requires an existing, non-root local account name.' >&2
        exit 2
    fi
fi

if $enable_greetd; then
    command -v systemctl >/dev/null 2>&1 || {
        echo '--enable-greetd currently supports systemd systems only. Install/enable your display manager manually on OpenRC/runit systems.' >&2
        exit 1
    }
    manager=$(readlink -f /etc/systemd/system/display-manager.service || true)
    if [[ -n $manager && -e $manager && ${manager##*/} != greetd.service ]]; then
        echo 'Another display manager is enabled. Install LunaDash without --enable-greetd and select it there.' >&2
        exit 1
    fi
fi

run() {
    printf '+ '; printf '%q ' "$@"; printf '\n'
    if ! $dry_run; then "$@"; fi
}

install_system() {
    local message=$1
    shift
    if [[ ${LUDASH_PREFER_PKEXEC:-0} == 1 ]]; then
        report_progress 82 authorization "Approve the system authorization request to continue installation."
        # Emit this marker only after pkexec has authorized the operation. Keep
        # progress-file writes in the unprivileged reader, not the root command.
        if ! run "${elevate[@]}" /bin/sh -c \
            'printf "%s\n" LUNADASH_INSTALL_AUTHORIZED; exec "$@"' \
            lunadash-install "$@" </dev/null 2>&1 | while IFS= read -r line; do
                if [[ $line == LUNADASH_INSTALL_AUTHORIZED ]]; then
                    report_progress 84 install "$message"
                else
                    printf '%s\n' "$line"
                fi
            done; then
            echo 'System installation failed or authorization was cancelled/unavailable. Use a desktop polkit agent, or run ./scripts/install-session.sh from a terminal.' >&2
            return 1
        fi
    else
        report_progress 84 install "$message"
        run "${elevate[@]}" "$@"
    fi
}

# Background updates must not wait on a hidden package/password prompt. The
# graphical path uses the registered desktop authentication agent instead.
$non_interactive && exec </dev/null

# Start before building so registration can finish before privilege elevation.
# An already registered session agent remains authoritative; duplicate agents
# exit on registration failure. Only the child started here is cleaned up.
auth_agent_pid=0
shell_work=''
cleanup_auth_agent() {
    if (( auth_agent_pid > 0 )); then
        kill "$auth_agent_pid" 2>/dev/null || true
        wait "$auth_agent_pid" 2>/dev/null || true
    fi
    [[ -z $shell_work ]] || rm -rf -- "$shell_work"
}
if [[ ${LUDASH_PREFER_PKEXEC:-0} == 1 ]] && ! $dry_run; then
    if "$project_dir/scripts/lunadash-polkit-agent" --print >/dev/null 2>&1; then
        "$project_dir/scripts/lunadash-polkit-agent" &
        auth_agent_pid=$!
        trap cleanup_auth_agent EXIT
        trap 'exit 130' HUP INT TERM
    fi
fi
trap 'cleanup_auth_agent' EXIT

report_progress 36 prepare "Preparing the LunaDash installation script."

if ! $skip_deps; then
    report_progress 38 dependencies "Installing or verifying build dependencies."
    deps=(bash "$project_dir/scripts/install-dependencies.sh")
    $dry_run && deps+=(--dry-run)
    run "${deps[@]}"
fi

setup_install_apps

if [[ $package_manager == pacman ]]; then
    command -v makepkg >/dev/null 2>&1 || { echo 'makepkg is required on Arch Linux.' >&2; exit 1; }
    report_progress 42 package "Preparing the Arch Linux package source."
    run "$project_dir/scripts/make-source.sh"
    (
        cd -- "$project_dir/packaging/arch"
        if $non_interactive || [[ ${LUDASH_PREFER_PKEXEC:-0} == 1 ]]; then
            report_progress 54 build "Building the Arch Linux package."
            run makepkg --force --cleanbuild --noconfirm
            mapfile -t packages < <(makepkg --packagelist)
            (("${#packages[@]}" > 0)) || { echo 'makepkg produced no package paths.' >&2; exit 1; }
            if ! $dry_run; then
                for package in "${packages[@]}"; do
                    [[ -f $package ]] || { echo "Built package is missing: $package" >&2; exit 1; }
                done
            fi
            install_system "Installing the newly built LunaDash package." pacman -U --noconfirm "${packages[@]}"
        else
            report_progress 54 build "Building and installing the Arch Linux package."
            run makepkg --syncdeps --force --install
        fi
    )
else
    for tool in cmake ninja; do
        command -v "$tool" >/dev/null 2>&1 || { echo "$tool is required. Run bash scripts/install-dependencies.sh first." >&2; exit 1; }
    done
    command -v cargo >/dev/null 2>&1 || { echo 'cargo is required to build Slint and SlintLu. Run bash scripts/install-dependencies.sh first.' >&2; exit 1; }
    shell_override=${LUDASH_SHELL_SOURCE_DIR:-}
    install_shell=ON
    [[ ${shell_choice:-lunadash} == lunadash ]] || install_shell=OFF
    if [[ $install_shell == OFF ]]; then
        # A custom shell or none: neither the LunaDash shell nor SlintLu is built.
        shell_source_dir=''
    elif [[ -n $shell_override ]]; then
        shell_source_dir=$(cd -- "$shell_override" && pwd)
        [[ -f $shell_source_dir/shell.slint ]] || {
            printf 'LUDASH_SHELL_SOURCE_DIR does not contain shell.slint: %s\n' "$shell_source_dir" >&2
            exit 1
        }
    elif $dry_run; then
        shell_source_dir="${TMPDIR:-/tmp}/lunadash-shell-pinned"
        printf '+ Fetch the pinned LunaDash-Shell revision into %s\n' "$shell_source_dir"
    else
        shell_work=$(mktemp -d "${TMPDIR:-/tmp}/lunadash-shell-install.XXXXXXXX")
        shell_source_dir="$shell_work/source"
        run bash "$project_dir/scripts/fetch-shell.sh" "$shell_source_dir"
    fi
    if [[ $install_shell == OFF ]]; then
        slintlu_source_dir=''
    elif [[ -n ${LUDASH_SLINTLU_SOURCE_DIR:-} ]]; then
        slintlu_source_dir=$(cd -- "$LUDASH_SLINTLU_SOURCE_DIR" && pwd)
    elif $dry_run; then
        slintlu_source_dir="${TMPDIR:-/tmp}/lunadash-slintlu-pinned"
        printf '+ Fetch the pinned SlintLu revision into %s\n' "$slintlu_source_dir"
    else
        slintlu_work=$(mktemp -d "${TMPDIR:-/tmp}/lunadash-slintlu-install.XXXXXXXX")
        slintlu_source_dir="$slintlu_work/source"
        run bash "$project_dir/scripts/fetch-slintlu.sh" "$slintlu_source_dir"
    fi
    report_progress 44 configure "Configuring the LunaDash release build."
    run cmake -S "$project_dir" -B "$build_dir" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
        -DLUDASH_INSTALL_SHELL="$install_shell" \
        -DLUDASH_SHELL_SOURCE_DIR="$shell_source_dir" \
        -DLUDASH_SLINTLU_SOURCE_DIR="$slintlu_source_dir"
    report_progress 58 build "Building LunaDash."
    run cmake --build "$build_dir" --parallel
    install_system "Installing LunaDash system files." cmake --install "$build_dir"
    install_system "Removing the obsolete compatibility session entry." \
        rm -f /usr/share/wayland-sessions/ludash.desktop
fi

report_progress 96 finalize "Finalizing the LunaDash installation."

# A former `cmake --install` to /usr/local shadows the packaged session: login managers list
# its session entry, and D-Bus and systemd prefer its portal backend.
if [[ $package_manager == pacman && -e /usr/local/bin/lunadash-compositor ]]; then
    cat >&2 <<'EOF'
Warning: an older LunaDash is installed under /usr/local (a manual CMake install). Its login
entry and portal backend take precedence over the package just installed. Remove it, for
example with `sudo xargs rm -rf < build/install_manifest.txt` from that build, or delete the
LunaDash files under /usr/local (bin, lib/libludash-*, libexec, share/lunadash, share/ludash,
share/wayland-sessions, share/dbus-1/services, share/xdg-desktop-portal, lib/systemd/user).
EOF
fi

install_greetd() {
    case "$package_manager" in
        pacman) run "${elevate[@]}" pacman -S --needed greetd greetd-tuigreet ;;
        apt) run "${elevate[@]}" env DEBIAN_FRONTEND=noninteractive apt-get install -y greetd tuigreet ;;
        dnf) run "${elevate[@]}" dnf install -y greetd tuigreet ;;
        zypper) run "${elevate[@]}" zypper --non-interactive install greetd tuigreet ;;
        apk) run "${elevate[@]}" apk add greetd greetd-tuigreet ;;
        xbps) run "${elevate[@]}" xbps-install -Sy greetd tuigreet ;;
        emerge) run "${elevate[@]}" emerge --noreplace gui-libs/greetd gui-apps/tuigreet ;;
        *)
            command -v greetd >/dev/null 2>&1 && command -v tuigreet >/dev/null 2>&1 || {
                echo 'Install greetd and tuigreet with your distribution package manager, then rerun --enable-greetd.' >&2
                exit 1
            }
            ;;
    esac
}

# tuigreet lists LunaDash with the other Wayland sessions; --autologin starts it once at boot.
configure_greetd() {
    local config=/etc/greetd/config.toml status=0
    local -a helper=(python3 "$project_dir/scripts/greetd-config.py" "$config")
    [[ -z $autologin ]] || helper+=(--autologin "$autologin")
    $dry_run && helper+=(--dry-run)
    greetd_config=$(mktemp)
    trap 'rm -f -- "$greetd_config"; cleanup_auth_agent' EXIT
    "${helper[@]}" > "$greetd_config" || status=$?
    case $status in
        0) ;;
        3)
            [[ -z $autologin ]] || { echo "greetd starts a greeter of its own in $config: set up auto-login there." >&2; exit 1; }
            echo "Keeping the greeter set in $config; choose LunaDash (Wayland) there."
            return
            ;;
        4) echo "Auto-login is already set in $config. Review it manually before reinstalling with this option." >&2; exit 1 ;;
        *) exit 1 ;;
    esac
    if $dry_run; then
        printf 'Would write %s, and /var/cache/tuigreet for the greeter account:\n' "$config"
        cat -- "$greetd_config"
        return
    fi
    [[ ! -e $config ]] || run "${elevate[@]}" cp -n -- "$config" "$config.lunadash-backup"
    run "${elevate[@]}" install -D -m 644 -- "$greetd_config" "$config"
    # Where tuigreet remembers the last user and session; the greeter account must own it.
    local greeter
    greeter=$(python3 -c 'import sys, tomllib; print(tomllib.load(open(sys.argv[1], "rb"))["default_session"]["user"])' "$greetd_config")
    run "${elevate[@]}" install -d -m 755 -o "$greeter" -g "$(id -gn -- "$greeter")" /var/cache/tuigreet
}

if $enable_greetd; then
    install_greetd
    configure_greetd
    run "${elevate[@]}" systemctl enable greetd.service
    run "${elevate[@]}" systemctl set-default graphical.target
fi

setup_write_profile
if [[ -n $shell_choice ]]; then
    shell_args=(python3 "$project_dir/scripts/setup-profile.py" --shell "$shell_choice")
    [[ -z $shell_command ]] || shell_args+=(--shell-command "$shell_command")
    run "${shell_args[@]}"
fi

if $dry_run; then
    echo "Dry run complete for installation path: $package_manager"
    exit 0
fi

cat <<EOF
Finished using installation path: $package_manager
Save your work, then log out or reboot when ready.
Choose LunaDash (Wayland) in the login screen. The first-run guide opens on login.
Recovery: select your previous desktop; remove only the optional
[initial_session] in /etc/greetd/config.toml from a TTY if needed. See docs/en/LOGIN_SESSION.md (English) or docs/zh/LOGIN_SESSION.md (繁體中文).
EOF
