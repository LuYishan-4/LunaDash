#!/usr/bin/env bash
# Sourced by install-session.sh; uses its run(), elevation and install options.

setup_ask() {
    local prompt=$1 default=$2 answer
    while true; do
        printf '%s [%s] ' "$prompt" "$([[ $default == yes ]] && printf Y/n || printf y/N)"
        IFS= read -r answer || { echo 'Setup cancelled before installation.' >&2; exit 1; }
        answer=${answer,,}
        [[ -n $answer ]] || answer=$default
        case "$answer" in
            y|yes) return 0 ;;
            n|no) return 1 ;;
            *) echo 'Enter y or n.' ;;
        esac
    done
}

setup_choose() {
    local first_install=true
    if command -v lunadash-compositor >/dev/null 2>&1 ||
       [[ -e ${XDG_STATE_HOME:-$HOME/.local/state}/lunadash/setup/complete.json ]]; then
        first_install=false
    fi
    if [[ $guide_mode == always && ! -t 0 ]]; then
        echo '--guided requires a terminal. Use --skip-guide with explicit setup options for a scripted installation.' >&2
        exit 2
    fi
    if [[ $guide_mode != always ]]; then
        [[ $guide_mode == auto && -t 0 && -t 1 ]] || return 0
        $first_install && ! $non_interactive && ! $dry_run && ! $setup_requested || return 0
    fi
    setup_requested=true
    cat <<'EOF'

LunaDash first-install guide: the LunaDash Wayland compositor, its Slint shell
(SlintLu) and their dependencies.

The reference layout uses a floating top panel, a centered launcher and a right
dashboard. LunaDash remains the compositor; the reference Niri/Noctalia session
and its machine-specific system configuration are not installed.
EOF
    if $with_shell && [[ -z $shell_choice ]]; then
        cat <<'EOF'

Desktop shell: what draws the panel, dock, launcher and notifications.
  1) LunaDash shell (recommended)
  2) Your own command, for example waybar or a Quickshell config
  3) None: only the compositor and the autostart list in config.toml
EOF
        local answer
        while [[ -z $shell_choice ]]; do
            printf 'Choose 1, 2 or 3 [1] '
            IFS= read -r answer || { echo 'Setup cancelled before installation.' >&2; exit 1; }
            case "${answer:-1}" in
                1) shell_choice=lunadash ;;
                2) shell_choice=custom ;;
                3) shell_choice=none ;;
                *) echo 'Enter 1, 2 or 3.' ;;
            esac
        done
        while [[ $shell_choice == custom && -z $shell_command ]]; do
            printf 'Shell command: '
            IFS= read -r shell_command || { echo 'Setup cancelled before installation.' >&2; exit 1; }
        done
    fi
    printf '\nInstallation: LunaDash core\nDesktop shell: %s\n' \
        "${shell_choice}${shell_command:+ ($shell_command)}"
    setup_ask 'Continue with these choices?' yes || { echo 'Setup cancelled before installation.'; exit 0; }
}

setup_write_profile() {
    $setup_requested || return 0
    run python3 "$project_dir/scripts/setup-profile.py" --complete
}
