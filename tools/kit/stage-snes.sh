#!/bin/bash
# Stage only the SNES changes over a verified RC6 factory baseline.
set -euo pipefail
if [[ $# != 2 ]]; then
    echo "usage: $0 SUPPLIED-CORE-DIRECTORY EMPTY-OUTPUT-DIRECTORY" >&2
    exit 2
fi
repo=$(cd "$(dirname "$0")/../.." && pwd)
trial=$repo/tools/emulator-trial/snes
inputs=$(realpath "$1")
mkdir -p "$2"
out=$(realpath "$2")
supa=mednafen_supafaust_libretro.so
bsnes=bsnes_mercury_performance_libretro.so
(
    cd "$inputs"
    sha256sum -c - <<HASH
1ee427ebb97b48a963d89e0449debad1a536358a8117a8055a87d02d6780179c  $supa
f4dcfee72acd7155b6cd5f3fb2e8a96bc3bd2e54eb60cb52cb2f5c02e57c1939  corrected/$bsnes
257b3e3d5c6a1db16b9fe8d3b6fff956732df7d8c8b0a4865ca6d6534fc9145c  supafaust-642d1d1.tar.gz
f7c27f3c59ded3816dce6a0e5cd82e186c9b0dbe6e6190cbe3611be6e31faf8e  bsnes-mercury-gamebird.tar.xz
HASH
)
mkdir "$out/writable" "$out/protected"
source_tree="$out/writable/gamebird-shell/third-party-source"
install -D -m 0644 "$inputs/corrected/$bsnes" "$out/protected/usr/lib/arm-linux-gnueabihf/libretro/$bsnes"
install -D -m 0644 "$inputs/$supa" "$out/writable/retroarch/config/cores/$supa"
install -D -m 0644 "$repo/docs/third-party/kit-emulators.md" "$out/writable/gamebird-shell/licenses/kit-emulators.md"
mkdir -p "$source_tree"/{supafaust,bsnes-mercury}
(
    cd "$source_tree/supafaust"
    install -m 0644 "$inputs/supafaust-642d1d1.tar.gz" "$trial/build-supafaust.sh" .
    tar -xOzf supafaust-642d1d1.tar.gz supafaust-642d1d1b6684aa7e306a02a89885f3f5456a5157/COPYING >COPYING
    sha256sum COPYING build-supafaust.sh supafaust-642d1d1.tar.gz >SHA256SUMS
)
(
    cd "$source_tree/bsnes-mercury"
    install -m 0644 "$trial"/{build-bsnes.sh,bsnes-header.patch,BSNES.md} .
    # Preserve the four independently pinned RC6 source files already on the factory image.
    cat >SHA256SUMS <<'HASH'
906e84ac76ee6bc7f49a3037167eb58ff49793033925879c4315b83139c95d2c  GAMEBIRD.txt
fe3eea6c599e23a00c08c5f5cb2320c30adc8f8687db5fcec9b79a662c53ff6b  bsnes-LICENSE
7fd8b8e47707e0a4458ceda911dd8f1a7b5930195b98b873c9058ad80aa1bffb  bsnes-gamebird.copyright
f7c27f3c59ded3816dce6a0e5cd82e186c9b0dbe6e6190cbe3611be6e31faf8e  bsnes-mercury-gamebird.tar.xz
HASH
    sha256sum BSNES.md bsnes-header.patch build-bsnes.sh >>SHA256SUMS
)
(cd "$out" && find protected writable -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum)
