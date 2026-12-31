#!/bin/sh
set -eu
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
exec "${CC:-arm-linux-gnueabihf-gcc}" -std=gnu11 -O2 -Wall -Wextra -Werror \
    -fPIC -shared -s -Wl,-z,defs,-z,relro,-z,now,-z,noexecstack \
    "$here/motion.c" -o "${1:?usage: build.sh output.so}" -ldl
