#!/bin/bash
# Build a scratch copy of the pinned GLES2 core with coarse timing probes.
set -eu
sha=f3f80fd37b9197559198cfc865e01ace36b934e09adc6fa50e5bdde9eba2e085
[[ $(sha256sum "$1" | cut -d' ' -f1) = "$sha" ]] || exit 1
here=$(realpath "$(dirname "$0")")
mkdir -m 700 "$2"
tar -xzf "$1" --strip-components=1 -C "$2"
mode=${3:-profile}
case $mode in
  profile) ;;
  prewarm|shader-only|release|batch-profile) patch -d "$2" -p1 < "$here/prewarm.patch" ;;
  *) echo "expected profile, prewarm, shader-only, batch-profile or release" >&2; exit 2 ;;
esac
cd "$2"
if [[ $mode = release || $mode = batch-profile ]]; then
    patch -p1 < "$here/extreme-g.patch"
    # Only the rendering translation units participate in link-time optimization.
    cat >> Makefile <<'EOF'

GLideN64/src/%.o custom/glsm/%.o: CXXFLAGS += -O3 -flto=auto
LDFLAGS += -O3 -flto=auto -march=armv8-a+crc -mtune=cortex-a53 -mfpu=neon-fp-armv8 -mfloat-abi=hard -marm
EOF
fi
# Current Khronos headers already define GLdouble.
sed -i '/typedef GLfloat GLdouble;/d' libretro-common/include/glsm/glsm.h
if [[ $mode != release && $mode != shader-only ]]; then
cp "$here/trace.h" .
sed -i '1i#include "../../trace.h"
s/api().ProcessDList();/gb_event(\x27D\x27); api().ProcessDList(); gb_event(\x27d\x27);/
s/api().UpdateScreen();/gb_event(\x27S\x27); api().UpdateScreen(); gb_event(\x27s\x27);/' GLideN64/src/CommonPluginAPI.cpp
sed -i '1i#include "../../../trace.h"
s/glCompileShader(fragmentShader);/gb_event(\x27C\x27); glCompileShader(fragmentShader);/
s/glLinkProgram(m_program);/glLinkProgram(m_program); gb_event(\x27c\x27);/' GLideN64/src/GLES2/GLSLCombiner_gles2.cpp
if [[ ${DRAW_PROFILE:-0} = 1 ]]; then
    python3 "$here/draw_profile.py" --instrument
fi
fi
export CFLAGS="-marm ${CFLAGS:-}" CXXFLAGS="-marm ${CXXFLAGS:-}"
make -j"${JOBS:-2}" platform=rpi3-mesa GIT_VERSION= CC="${CC:-gcc}" CXX="${CXX:-g++}"
