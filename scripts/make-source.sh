#!/bin/sh
set -eu
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)

# Keep required inputs strict instead of skipping omissions.
set -- meson.build meson.options .clang-format LICENSE README.md install.sh src data \
  scripts docs subprojects/packagefiles packaging/arch/PKGBUILD \
  flake.nix flake.lock nix
for entry do
  if [ ! -e "$project_dir/$entry" ]; then
    printf 'Missing required source path: %s\n' "$entry" >&2
    exit 1
  fi
done
# Stage beside the final archive so a failed tar never replaces a good package.
metadata=$(mktemp -d "$project_dir/packaging/arch/.make-source.XXXXXX")
trap 'rm -rf "$metadata"' EXIT
trap 'exit 129' HUP
trap 'exit 130' INT
trap 'exit 143' TERM
# KrakenWX and nkwx-zone as their main is now, so the package builds without network access
# (arch-meson never downloads a wrap). The shell and
# SlintLu are packaged on their own. The wraps are added by name: the checkouts under
# subprojects/ may hold local work and are not packaged.
mkdir -p "$metadata/subprojects"
cp -- "$project_dir"/subprojects/*.wrap "$metadata/subprojects/"
bash "$project_dir/scripts/fetch-subprojects.sh" --into "$metadata/subprojects" krakenwx nkwx-zone
# The guided installer records the exact fetched commit before invoking this
# packager. Never borrow a parent directory's Git revision or trust arbitrary
# version-file contents.
if [ -e "$project_dir/.git" ]; then
  revision=$(git -C "$project_dir" rev-parse HEAD)
  if [ -n "$(git -C "$project_dir" status --porcelain --untracked-files=no)" ]; then
    revision="$revision-dirty"
  fi
elif [ -f "$project_dir/.lunadash-revision" ]; then
  revision=$(cat "$project_dir/.lunadash-revision")
  if [ "${#revision}" -ne 40 ] && [ "${#revision}" -ne 46 ] ||
     ! printf '%s\n' "$revision" | grep -Eq '^[0-9a-f]{40}(-dirty)?$'; then
    echo 'Invalid source revision.' >&2
    exit 1
  fi
else
  echo 'Source must be a Git checkout or contain a .lunadash-revision.' >&2
  exit 1
fi
printf '%s\n' "$revision" > "$metadata/.lunadash-revision"
lunadash_version=$(sed -n "s/^    version: '\([^']*\)',$/\1/p" "$project_dir/meson.build" | head -n1)
if [ -z "$lunadash_version" ]; then
    echo 'Unable to read the project version from meson.build.' >&2
    exit 1
fi
tar -czf "$metadata/lunadash-${lunadash_version}.tar.gz" \
  --exclude='__pycache__' --exclude='*.pyc' --exclude='.git' --exclude='target' \
  --transform="s,^,lunadash-${lunadash_version}/," -C "$project_dir" "$@" \
  -C "$metadata" .lunadash-revision subprojects
mv -f -- "$metadata/lunadash-${lunadash_version}.tar.gz" \
  "$project_dir/packaging/arch/lunadash-${lunadash_version}.tar.gz"
