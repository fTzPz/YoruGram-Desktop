#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
destination=${1:-"$root/upstream"}
readarray -t upstream < "$root/upstream.lock"
origin=${upstream[0]%$'\r'}
revision=${upstream[1]%$'\r'}
if [[ -e "$destination" ]]; then
    printf 'Choose an empty destination path: %s\n' "$destination" >&2
    exit 1
fi

git init --quiet "$destination"
git -C "$destination" remote add origin "$origin"
git -C "$destination" fetch --no-tags --depth=1 origin "$revision"
git -C "$destination" -c core.autocrlf=false checkout --quiet --detach FETCH_HEAD
test "$(git -C "$destination" rev-parse HEAD)" = "$revision"
git -C "$destination" apply --check "$root/patches/arigram.patch"
git -C "$destination" apply "$root/patches/arigram.patch"
git -C "$destination" apply --check "$root/patches/account-tools.patch"
git -C "$destination" apply "$root/patches/account-tools.patch"
git -C "$destination" apply --check "$root/patches/message-guard.patch"
git -C "$destination" apply "$root/patches/message-guard.patch"
git -C "$destination" apply --check "$root/patches/arimoderation.patch"
git -C "$destination" apply "$root/patches/arimoderation.patch"
git -C "$destination" apply --check "$root/patches/arivpn-catalog.patch"
git -C "$destination" apply "$root/patches/arivpn-catalog.patch"
git -C "$destination" apply --check "$root/patches/arivpn-client-launch.patch"
git -C "$destination" apply "$root/patches/arivpn-client-launch.patch"
git -C "$destination" apply --check "$root/patches/windows-low-memory.patch"
git -C "$destination" apply "$root/patches/windows-low-memory.patch"
git -C "$destination" apply --check "$root/patches/local-safety.patch"
git -C "$destination" apply "$root/patches/local-safety.patch"
git -C "$destination" apply --check "$root/patches/arishield-dashboard.patch"
git -C "$destination" apply "$root/patches/arishield-dashboard.patch"
git -C "$destination" apply --check "$root/patches/emergency.patch"
git -C "$destination" apply "$root/patches/emergency.patch"
git -C "$destination" diff --check
if [[ "${2:-}" == "--submodules" ]]; then
    git -C "$destination" submodule update --init --recursive
fi
