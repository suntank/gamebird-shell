#!/usr/bin/env bash
# Build the Game Bird client overlay from the original handheld source and SDK.
set -euo pipefail
export LC_ALL=C
if [[ $# != 4 ]]; then
    echo "Usage: $0 PLATOON_GIT ARMHF_SDK RC4_GAME EMPTY_OUTPUT" >&2
    exit 2
fi
tools=$(realpath "$(dirname "$0")")
repo=$(realpath "$1")
sdk=$(realpath "$2")
game=$(realpath "$3")
mkdir -p "$4"
out=$(realpath "$4")
[[ -z $(ls -A "$out") ]] || { echo "Use an empty build directory" >&2; exit 1; }
commit=a8954e00ba485395f13b61fba9e9af9e8920af2d
(cd "$game" && sha256sum -c - <<'HASHES'
5b9f157e8daaf41039d9ad031a4cf39a9876534a19af1412c7e0edfa0927fa63  quake2
14bdfd5524b248e8a4c8516162b94d18d728a2294307c2532a9933e569772e8a  baseq2/gamebird.cfg
207091f9df916b5049f5f64df2b55c76615eacf3faa3d90b624525b40463ef7c  README.txt
HASHES
)
(cd "$sdk" && sha256sum -c - <<'HASHES'
6d20642359e1cf42f1f091654cc1c2e0bf063b7c6c54cb478344ddf36bc4b179  libSDL2.so
HASHES
)
cd "$out"
ln -s "$sdk" sdk
mkdir source
git -C "$repo" archive "$commit" src Makefile packaging/gamebird tests/input tests/screen_image |
    tar -xC source
cd source
cmp packaging/gamebird/gamebird.cfg "$game/baseq2/gamebird.cfg"
patch --batch -F0 -p1 < "$tools/physical-buttons.patch"
patch --batch -F0 -p1 < "$tools/tv-controllers.patch"
patch --batch -F0 -p1 < "$tools/tv-menus.patch"
cmp <(grep '^bind ' packaging/gamebird/gamebird.cfg) <(grep '^bind ' "$game/baseq2/gamebird.cfg")

"$tools/build-arm.sh"
deps() { arm-linux-gnueabihf-readelf -d "$1" | grep NEEDED | sort; }
diff -u <(deps "$game/quake2") <(deps ../quake2)
sh tests/input/run_gamebird_tests.sh
sh tests/input/run_event_tests.sh
sh tests/input/run_sdl2_snes_tests.sh
sh tests/screen_image/run_gamebird_hud_tests.sh
sh tests/screen_image/run_tv_menu_tests.sh
arm-linux-gnueabihf-gcc -std=c11 -D_DEFAULT_SOURCE -DYQ2ARCH='"test"' -DYQ2OSTYPE='"test"' \
    -O1 -UNDEBUG -ffunction-sections -fdata-sections -I. -static "$tools/test-labels.c" \
    src/client/cl_keyboard.c src/client/cl_splitscreen.c src/common/shared/shared.c \
    -Wl,--gc-sections -lm -o ../test-labels
"${QEMU_ARM:-qemu-arm}" ../test-labels packaging/gamebird/gamebird.cfg
mkdir -p ../payload/baseq2
install -m 755 ../quake2 packaging/gamebird/launch.sh ../payload/
install -m 644 packaging/gamebird/gamebird.cfg ../payload/baseq2/
sed -e 's/A \/ B                 Fire \/ jump/A (East) \/ B (South)  Fire \/ jump/' \
    -e 's/North face button     Aim/North (X)             Aim/' \
    -e 's/East face button      Use/West (Y)              Use/' \
    -e '/^See packaging\/gamebird\/README.md/i\
Before building, apply physical-buttons.patch, tv-controllers.patch and\
tv-menus.patch in that order with patch -F0 -p1. See tools/kit/platoon in\
the Game Bird shell source for the patches and build instructions.\
' "$game/README.txt" > ../payload/README.txt
cd ../payload
sha256sum README.txt baseq2/gamebird.cfg launch.sh quake2 | tee ../payload.sha256
