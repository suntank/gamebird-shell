#!/bin/sh
# Run from a private scratch directory. Supply the directory containing libretro.h.
set -eu
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
: "${1:?usage: build.sh include-directory [output.so]}"
test -f "$1/libretro.h"
exec "${CC:-arm-linux-gnueabihf-gcc}" -std=gnu11 -O2 -Wall -Wextra -Werror \
    -fPIC -shared -Wl,-z,defs,-z,relro,-z,now -I"$1" "$here/measure.c" \
    -o "${2:-measure.so}" -ldl -pthread
