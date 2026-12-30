#!/bin/bash
# Supply fresh git checkouts named mgba, clown (recursive submodules), quicknes.
set -euo pipefail
here=$(dirname "$(realpath "$0")")
cd "${1:?source checkout directory}"
dest=$(realpath "${2:?new destination directory}")
mkdir "$dest"
for spec in mgba:26b7884bc25a5933960f3cdcd98bac1ae14d42e2 clown:a4e557c73258e890fd94542d88c6249d8d98ed75 quicknes:19249b49fc7432598faad0989ee2fd4d5df6b257; do
    repo=${spec%:*}
    [[ $(git -C "$repo" rev-parse HEAD) == "${spec#*:}" && -z $(git -C "$repo" status --porcelain) ]]
done
git -C clown submodule status --recursive >"$dest/submodules.txt"
if grep -q '^[^ ]' "$dest/submodules.txt"; then exit 1; fi
# Omit unrelated frontends, binary samples, tests, optional codecs and ROM fixtures.
tar cf - --exclude=.git --exclude=.github --exclude=tests --exclude=clown/libretro-common \
    --exclude=clown/common/clowncd/libraries/chd --exclude=mgba/src/platform --exclude=mgba/src/third-party \
    mgba/{CMakeLists.txt,version.cmake,LICENSE,README.md,CHANGES,include,res/licenses,src} \
    clown quicknes | tar xf - -C "$dest"
tar cf - clown/libretro-common/include/{libretro,retro_endianness,retro_inline}.h clown/common/clowncd/libraries/chd/libchdr/include/dr_libs/dr_flac.h mgba/src/platform/{test,cmake,libretro,posix,video-backend.h} \
    mgba/src/third-party/{blip_buf,inih} | tar xf - -C "$dest"
install -m755 "$here/build-cartridge-cores.sh" "$dest/"
if find "$dest" -type l -o -iregex '.*\.\(gb\|gba\|gbc\|nes\|bin\|gen\|rom\|zip\|flac\|ogg\|wav\|mp3\|7z\|sfc\|iso\)' | grep .; then exit 1; fi
tar -C "$dest" --sort=name --mtime=@0 --owner=0 --group=0 -cJf "$dest.tar.xz" .
