#!/bin/bash
# Build under the caller's scratch tree only. See README for source revisions.
set -eu
src=$(realpath "$1")
out=$(realpath -m "$2")
mkdir -m 700 "$out"
mkdir "$out/plugins" "$out/data"
cp "$src"/{core,input-sdl,video-glide64mk2}/data/*.ini "$out/data/"
cat "$(dirname "$0")/GameBird.ini" >> "$out/data/InputAutoCfg.ini"
python3 "$(dirname "$0")/instrument.py" --gles "$src/core" "$src/audio-sdl" "$out/measured"
for component in ui-console input-sdl rsp-hle video-glide64mk2; do
    cp -R "$src/$component" "$out/"
    # Core f82b37bf added a region callback after UI 3ad5cbb shipped.
    if [[ $component = ui-console ]]; then
        sed -i '/^    media_loader_get_dd_rom,$/i\    NULL,' "$out/$component/src/main.c"
    fi
    make -C "$out/$component/projects/unix" -j2 all APIDIR="$src/core/src/api" \
        OPTFLAGS=-O3 USE_GLES=1 HIRES=0 USE_FRAMESKIPPER=0
done
cp "$out/ui-console/projects/unix/mupen64plus" "$out/"
cp "$out"/{input-sdl,rsp-hle,video-glide64mk2}/projects/unix/mupen64plus-*.so "$out/plugins/"
