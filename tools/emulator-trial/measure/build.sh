#!/bin/sh
# Run from a private scratch directory. Supply the directory containing libretro.h.
set -eu
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
: "${1:?usage: build.sh include-directory [measure.so [prefer.so]]}"
test -f "$1/libretro.h"
output=${2:-measure.so}
motion=${3:-"$(dirname -- "$output")/prefer.so"}
test "$output" != "$motion"
build() {
    "${CC:-arm-linux-gnueabihf-gcc}" -std=gnu11 -O2 -Wall -Wextra -Werror \
        -fPIC -shared -Wl,-z,defs,-z,relro,-z,now -I"$1" "$here/$2.c" \
        -o "$3" -ldl -pthread
}
build "$1" measure "$output"
build "$1" prefer "$motion"
