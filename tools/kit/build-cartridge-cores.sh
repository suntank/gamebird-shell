#!/bin/bash
# Cross-build from the three source trees in cartridge-cores.tar.xz.
# Run in a clean directory outside any git checkout.
set -euo pipefail
export LC_ALL=C
export PKG_CONFIG_LIBDIR=/nonexistent
flags="-mcpu=cortex-a53 -mfpu=neon-fp-armv8 -mfloat-abi=hard -fno-strict-aliasing"
cross=(-DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=armv7l
       -DCMAKE_C_COMPILER=arm-linux-gnueabihf-gcc -DCMAKE_CXX_COMPILER=arm-linux-gnueabihf-g++
       -DCMAKE_C_FLAGS="$flags" -DCMAKE_CXX_FLAGS="$flags" -DCMAKE_BUILD_TYPE=Release
       -DCMAKE_DISABLE_FIND_PACKAGE_Git=ON -DCMAKE_SKIP_RPATH=ON)
cmake -S mgba -B build-mgba "${cross[@]}" -DBUILD_LIBRETRO=ON -DSKIP_LIBRARY=ON \
    -DBUILD_QT=OFF -DBUILD_SDL=OFF -DBUILD_GL=OFF -DBUILD_GLES2=OFF -DBUILD_GLES3=OFF \
    -DUSE_DEBUGGERS=OFF -DUSE_ELF=OFF -DUSE_LUA=OFF -DENABLE_SCRIPTING=OFF -DUSE_EDITLINE=OFF \
    -DUSE_LIBZIP=OFF -DUSE_MINIZIP=OFF -DUSE_FFMPEG=OFF -DUSE_LZMA=OFF -DDISABLE_DEPS=ON
cmake --build build-mgba -j4 --target mgba_libretro
cmake -S clown -B build-clown "${cross[@]}" -DCLOWNCD_CHD=OFF -DCMAKE_DISABLE_FIND_PACKAGE_SndFile=ON
cmake --build build-clown -j4 --target clownmdemu_libretro
CFLAGS="$flags" make -C quicknes -j4 platform=unix CC=arm-linux-gnueabihf-gcc HAVE_HDPACK=0 GIT_VERSION=19249b4
mkdir -p cores
for core in build-mgba/mgba_libretro.so build-clown/clownmdemu_libretro.so quicknes/quicknes_libretro.so; do
    arm-linux-gnueabihf-strip --strip-unneeded -o "cores/${core##*/}" "$core"
done
sha256sum cores/*.so
