#!/bin/sh
# Rebuild the ARMhf trial core offline with the upstream rpi3 (Cortex-A53) target.
set -eu
if [ "$#" -ne 2 ]; then
    echo "usage: $0 supafaust-642d1d1.tar.gz NEW-BUILD-DIRECTORY" >&2
    exit 2
fi
archive=$(realpath "$1")
expected=257b3e3d5c6a1db16b9fe8d3b6fff956732df7d8c8b0a4865ca6d6534fc9145c
printf '%s  %s\n' "$expected" "$archive" | sha256sum --check -
mkdir -- "$2"
cd "$2"
mkdir src tmp
export TMPDIR="$PWD/tmp"
tar -xzf "$archive" -C src --strip-components=1
test ! -e src/mednafen/snes_faust/apu_ipl.inc
grep -q '^#define MDFN_SNES_FAUST_SPC700_IPL_HLE 1$' src/mednafen/snes_faust/apu.cpp
make -C src -j2 platform=rpi3 CC=arm-linux-gnueabihf-gcc CXX=arm-linux-gnueabihf-g++ GIT_VERSION=-642d1d1
core=mednafen_supafaust_libretro.so
arm-linux-gnueabihf-strip --strip-unneeded -o "$core" "src/$core"
arm-linux-gnueabihf-readelf -A "$core" | grep 'Tag_ABI_VFP_args: VFP registers'
sha256sum "$core"
