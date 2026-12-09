#!/usr/bin/env bash
# Fetches KrakenWX, LunaDash's display-server library, at the pinned revision
# (GitHub, then its mirror).
set -euo pipefail

project_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
destination=${1:?Usage: fetch-krakenwx.sh DESTINATION [REVISION]}
revision=${2:-$(cat "$project_dir/packaging/krakenwx-revision")}

exec bash "$project_dir/scripts/fetch-pinned.sh" KrakenWX \
    https://github.com/LunaDashWM/KrakenWX.git "$destination" "$revision"
