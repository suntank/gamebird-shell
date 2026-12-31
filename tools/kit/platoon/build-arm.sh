#!/usr/bin/env bash
# Run from the client source directory with the ARM SDK at ../sdk.
set -euo pipefail
export LC_ALL=C
# Use the original compiler and flags. 1798545600 reproduces the RC4 date.
export SOURCE_DATE_EPOCH=1798632000
mkdir -p release/baseq2
make -j2 CC=arm-linux-gnueabihf-gcc YQ2_ARCH=arm WITH_SDL3=no WITH_OPENAL=no WITH_CURL=yes \
    CFLAGS="-O2 -Wall -pipe -fomit-frame-pointer -mcpu=cortex-a53 -mfpu=neon-fp-armv8 -mfloat-abi=hard" \
    INCLUDE="-I../sdk/arm-linux-gnueabihf -I../sdk" SDLCFLAGS="-I../sdk/SDL2 -D_REENTRANT" \
    SDLLDFLAGS="-L../sdk -lSDL2" LDFLAGS="-L../sdk -Wl,--allow-shlib-undefined" \
    config release/quake2
arm-linux-gnueabihf-strip -o ../quake2 release/quake2
