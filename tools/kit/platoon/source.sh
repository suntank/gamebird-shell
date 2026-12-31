#!/usr/bin/env bash
# Create a deterministic archive of the modified GPL client and build tools.
set -euo pipefail
[[ $# == 2 ]] || { echo "Usage: $0 PLATOON_GIT ARCHIVE.tar.gz" >&2; exit 2; }
tools=$(realpath "$(dirname "$0")")
commit=a8954e00ba485395f13b61fba9e9af9e8920af2d
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
src=$tmp/plastic-platoon-client
mkdir -p "$src/tools/kit/platoon"
git -C "$1" archive "$commit" src Makefile LICENSE HISTORY.md ASSET-LICENSE.md \
    packaging/gamebird tests/input tests/screen_image | tar -xC "$src"
patch --batch -F0 -p1 -d "$src" < "$tools/physical-buttons.patch"
patch --batch -F0 -p1 -d "$src" < "$tools/tv-controllers.patch"
patch --batch -F0 -p1 -d "$src" < "$tools/tv-menus.patch"
install -m 644 "$tools"/{README.md,physical-buttons.patch,tv-controllers.patch,tv-menus.patch,test-labels.c} "$src/tools/kit/platoon/"
install -m 755 "$tools"/{stage,source,build-arm}.sh "$src/tools/kit/platoon/"
cp "$tools/README.md" "$src/README.md"
LC_ALL=C tar --sort=name --mtime=@1798632000 --owner=0 --group=0 --numeric-owner \
    --mode='u+rwX,go+rX,go-w' -C "$tmp" -cf - plastic-platoon-client | gzip -n > "$2"
sha256sum "$2"
