#!/usr/bin/env bash
# Fetches a branch of a GitHub repository, as it is now, into DESTINATION: a new
# directory, or one this script made before, which is then brought up to date.
# GitHub is tried first, then the gh-proxy.org mirror; LUNADASH_GIT_MIRRORS
# replaces that mirror list (space-separated URL prefixes, empty for GitHub only).
set -euo pipefail

usage='Usage: fetch-git.sh NAME URL DESTINATION BRANCH'
name=${1:?$usage}
repository=${2:?$usage}
destination=${3:?$usage}
branch=${4:?$usage}

[[ $branch =~ ^[A-Za-z0-9][A-Za-z0-9._/-]*$ && $branch != *..* ]] || {
    printf 'Invalid %s branch: %s\n' "$name" "$branch" >&2
    exit 2
}
if [[ ! -e $destination ]]; then
    git -c maintenance.auto=false init --quiet "$destination"
    git -C "$destination" remote add origin "$repository"
fi

read -ra mirrors <<< "${LUNADASH_GIT_MIRRORS-https://gh-proxy.org/}"
sources=("$repository")
for prefix in "${mirrors[@]}"; do sources+=("$prefix$repository"); done

fetched=false
for url in "${sources[@]}"; do
    if env GIT_TERMINAL_PROMPT=0 git -c http.lowSpeedLimit=1000 -c http.lowSpeedTime=20 \
        -C "$destination" fetch --quiet --no-tags --depth=1 "$url" "$branch"; then
        fetched=true
        [[ $url == "$repository" ]] || printf 'Fetched %s through %s\n' "$name" "$url"
        break
    fi
    printf 'Could not fetch %s from %s\n' "$name" "$url" >&2
done
$fetched || {
    printf 'Fetching %s %s failed from every source.\n' "$name" "$branch" >&2
    exit 1
}
git -C "$destination" checkout --quiet --force --detach FETCH_HEAD
printf 'Fetched %s %s (%s)\n' "$name" "$branch" "$(git -C "$destination" rev-parse --short HEAD)"
