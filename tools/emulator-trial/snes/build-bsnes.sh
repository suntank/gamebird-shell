#!/bin/sh
# RC6 bsnes-mercury Performance with support for 32 KiB-aligned payloads.
set -eu
if [ "$#" -ne 2 ]; then
    echo "usage: $0 bsnes-mercury-gamebird.tar.xz NEW-BUILD-DIRECTORY" >&2
    exit 2
fi
patch_file="$(dirname "$(realpath "$0")")/bsnes-header.patch"
archive=$(realpath "$1")
expected=f7c27f3c59ded3816dce6a0e5cd82e186c9b0dbe6e6190cbe3611be6e31faf8e
printf '%s  %s\n' "$expected" "$archive" | sha256sum --check -
mkdir -- "$2"
cd "$2"
tar -xf "$archive"
cd bsnes-mercury-gamebird
patch -p1 --fuzz=0 < "$patch_file"
sh build-armhf.sh
cp bsnes_mercury_performance_libretro.so ..
cd ..
sha256sum bsnes_mercury_performance_libretro.so
