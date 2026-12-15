#!/usr/bin/env bash
# Fetches LunaDash's pinned Git subprojects (subprojects/*.wrap) through fetch-pinned.sh:
# GitHub first, then the mirrors in LUNADASH_GIT_MIRRORS. Each lands where Meson expects
# it, with its overlay from subprojects/packagefiles/ applied, so `meson setup` needs no
# network for it afterwards. Existing checkouts are left alone.
#
# Usage: fetch-subprojects.sh [--into DIR] [NAME...]
#   NAME     a wrap name; default: krakenwx lunadash-shell slintlu
#   --into   fetch into DIR instead of subprojects/ (source packages)
set -euo pipefail

project_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
subprojects=$project_dir/subprojects
destination_root=$subprojects
if [[ ${1:-} == --into ]]; then
    destination_root=${2:?Usage: fetch-subprojects.sh [--into DIR] [NAME...]}
    shift 2
fi
(($#)) || set -- krakenwx lunadash-shell slintlu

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
    if [[ -e $destination ]]; then
        printf 'Keeping the existing %s\n' "$destination"
        continue
    fi
    bash "$project_dir/scripts/fetch-pinned.sh" "$name" "$url" "$destination" "$revision"
    [[ -z $overlay ]] || cp -a -- "$subprojects/packagefiles/$overlay/." "$destination/"
done
