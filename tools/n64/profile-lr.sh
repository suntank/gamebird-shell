#!/bin/bash
# Build a scratch copy of the pinned GLES2 core with coarse timing probes.
set -eu
sha=f3f80fd37b9197559198cfc865e01ace36b934e09adc6fa50e5bdde9eba2e085
[[ $(sha256sum "$1" | cut -d' ' -f1) = "$sha" ]] || exit 1
here=$(realpath "$(dirname "$0")")
mkdir -m 700 "$2"
tar -xzf "$1" --strip-components=1 -C "$2"
case ${3:-profile} in
  profile) ;;
  prewarm|release) patch -d "$2" -p1 < "$here/prewarm.patch" ;;
  *) echo "expected profile, prewarm or release" >&2; exit 2 ;;
esac
cd "$2"
# Current Khronos headers already define GLdouble.
sed -i '/typedef GLfloat GLdouble;/d' libretro-common/include/glsm/glsm.h
if [ "${3:-profile}" != release ]; then
cp "$here/trace.h" .
sed -i '1i#include "../../trace.h"
s/api().ProcessDList();/gb_event(\x27D\x27); api().ProcessDList(); gb_event(\x27d\x27);/
s/api().UpdateScreen();/gb_event(\x27S\x27); api().UpdateScreen(); gb_event(\x27s\x27);/' GLideN64/src/CommonPluginAPI.cpp
sed -i '1i#include "../../../trace.h"
s/glCompileShader(fragmentShader);/gb_event(\x27C\x27); glCompileShader(fragmentShader);/
s/glLinkProgram(m_program);/glLinkProgram(m_program); gb_event(\x27c\x27);/' GLideN64/src/GLES2/GLSLCombiner_gles2.cpp
fi
export CFLAGS="-marm ${CFLAGS:-}" CXXFLAGS="-marm ${CXXFLAGS:-}"
make -j2 platform=rpi3-mesa GIT_VERSION= CC="${CC:-gcc}" CXX="${CXX:-g++}"
