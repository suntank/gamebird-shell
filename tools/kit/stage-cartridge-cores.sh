#!/bin/bash
# Add built cores and complete source to a fresh copy of the emulator payload.
set -euo pipefail
export LC_ALL=C
base=$(realpath "${1:?directory containing cartridge-cores.tar.xz and extracted build}")
work=$(realpath "${2:?private kit work directory}")
src=$base/cartridge-cores
payload=$work/emulator-payload
notices=$payload/gamebird-shell/licenses/cartridge
mkdir "$notices"
install -m644 docs/third-party/cartridge-cores.md "$notices/README.md"
install -m644 "$src/mgba/LICENSE" "$notices/MPL-2.0"
install -m644 "$src/mgba/res/licenses/inih.txt" "$notices/"
install -m644 "$src/mgba/res/licenses/blip_buf.txt" "$notices/LGPL-2.1"
install -m644 "$src/clown/LICENCE.txt" "$notices/AGPL-3"
install -m644 "$src/quicknes/LICENSE" "$notices/GPL-2"
install -m644 "$src/clown/common/clowncd/LICENCE.txt" "$notices/clowncd.txt"
install -m644 "$src/clown/common/clowncd/libraries/clownresampler/LICENCE.txt" "$notices/clownresampler.txt"
install -m644 "$src/clown/common/core/libraries/clowncommon/licence.txt" "$notices/clowncommon.txt"
install -m644 "$base/cartridge-cores.tar.xz" "$payload/gamebird-shell/third-party-source/"
for core in mgba quicknes clownmdemu; do
    file=$src/cores/${core}_libretro.so
    readelf -h "$file" | grep -q 'hard-float ABI'
    if readelf -d "$file" | grep -E 'RPATH|RUNPATH'; then exit 1; fi
    install -m755 "$file" "$payload/retroarch/config/cores/"
done
cd "$payload"
sha256sum retroarch/config/cores/*.so >gamebird-shell/licenses/core-binaries.sha256
find . -type f -print0 | sort -z | xargs -0 sha256sum >"$work/emulator-payload.sha256"
