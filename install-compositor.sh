#!/usr/bin/env bash
# Installs only the LunaDash compositor (the lunadash package): no LunaDash shell
# and no SlintLu. Sessions start the compositor alone, a shell installed later
# (lunadash-shell), or your own (--shell custom --shell-command CMD).
# install.sh installs the full desktop. Options are install.sh's.
#
# curl -fsSL https://raw.githubusercontent.com/LuYishan-4/LunaDash/dev/install-compositor.sh | bash
set -euo pipefail

script=${BASH_SOURCE[0]:-}
if [[ -n $script && -f $(dirname -- "$script")/install.sh ]]; then
    exec bash "$(dirname -- "$script")/install.sh" --compositor-only "$@"
fi
# Piped into bash: install.sh downloads the source itself.
installer=$(curl -fsSL --connect-timeout 10 https://raw.githubusercontent.com/LuYishan-4/LunaDash/dev/install.sh)
exec bash -c "$installer" install.sh --compositor-only "$@"
