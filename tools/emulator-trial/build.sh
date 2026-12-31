#!/bin/bash
# Build a throw-away shell for each side. Neither tree replaces any installed file.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(git -C "$here" rev-parse --show-toplevel)
dir=$(realpath "$1")
sdk=$(realpath "$2")
ref=${3:-HEAD}
build_one() {
    local name=$1 sha src out
    sha=$(git -C "$root" rev-parse "$2^{commit}")
    src="$dir/source-$name"
    out="$dir/arm-$name"
    mkdir "$src"
    git -C "$root" archive "$sha" | tar xf - -C "$src"
    patch --batch --fuzz=0 -p1 -d "$src" < "$here/session.patch"
    cmake -S "$src" -B "$out" -DCMAKE_TOOLCHAIN_FILE="$sdk" -DCMAKE_BUILD_TYPE=Release \
      -DBUILD_TESTING=OFF -DGBSHELL_BUILD_COMMIT="$sha" -DGBSHELL_BUILD_SERVICES=ON
    cmake --build "$out" --parallel 3 --target gbshell gblaunch
}
build_one a b03d183316b39bcad94ffa813ceab7e711483505
build_one b "$ref"
