#!/usr/bin/env bash
# Fetches LunaDash's Git subprojects (subprojects/*.wrap) at their branch as it is now,
# through fetch-git.sh: GitHub first, then the mirrors in LUNADASH_GIT_MIRRORS. Each lands
# where Meson expects it, with its overlay from subprojects/packagefiles/ applied, so
# `meson setup` needs no network for it afterwards. A checkout fetched here before is
# brought up to date; any other one (a link to your own clone, say) is left alone.
#
# Usage: fetch-subprojects.sh [--into DIR] [NAME...]
#   NAME     a wrap name; default: krakenwx nkwx-zone lunadash-shell slintlu
#   --into   fetch into DIR instead of subprojects/ (source packages)
set -euo pipefail

project_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
subprojects=$project_dir/subprojects
destination_root=$subprojects
if [[ ${1:-} == --into ]]; then
    destination_root=${2:?Usage: fetch-subprojects.sh [--into DIR] [NAME...]}
    shift 2
fi
(($#)) || set -- krakenwx nkwx-zone lunadash-shell slintlu

# wrap_value <wrap file> <key>
wrap_value() { sed -n "s/^$2 *= *//p" "$1" | head -n 1; }

mkdir -p -- "$destination_root"
for name do
    wrap=$subprojects/$name.wrap
    [[ -f $wrap ]] || { printf 'No such wrap: %s\n' "$wrap" >&2; exit 2; }
    grep -qx '\[wrap-git\]' "$wrap" || {
        printf '%s is not a Git wrap; Meson downloads it.\n' "$name" >&2
        exit 2
    }
    url=$(wrap_value "$wrap" url)
    revision=$(wrap_value "$wrap" revision)
    directory=$(wrap_value "$wrap" directory)
    overlay=$(wrap_value "$wrap" patch_directory)
    destination=$destination_root/${directory:-$name}
    if [[ -L $destination ]] || { [[ -e $destination ]] && [[ ! -e $destination/.git/lunadash-fetched ]]; }; then
        printf 'Keeping the existing %s\n' "$destination"
        continue
    fi
    bash "$project_dir/scripts/fetch-git.sh" "$name" "$url" "$destination" "$revision"
    touch -- "$destination/.git/lunadash-fetched"
    [[ -z $overlay ]] || cp -a -- "$subprojects/packagefiles/$overlay/." "$destination/"
done
