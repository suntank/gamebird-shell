#!/bin/bash
# Run from a scratch directory. The fixture is an original libretro program.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
inc=$(realpath "${1:?usage: test.sh directory-containing-libretro.h}")
export CC=${CC:-gcc}
dir=$(mktemp -d "$PWD/psx-test.XXXXXXXX")
cd "$dir"
export TMPDIR=$PWD
"$here/build.sh" "$PWD/gamebird_psx_motion.so"
flags=(-I"$inc" -Wall -Wextra -Wno-unused-parameter -Werror -O2 "$here/../emulator-trial/measure/fixture.c")
"$CC" "${flags[@]}" -DFIXTURE_DSO -fPIC -shared -o fixture.so
"$CC" "${flags[@]}" -L. -l:fixture.so -ldl -pthread -o frontend
for enabled in 0 1; do
    preload=
    if [[ $enabled == 1 ]]; then preload="$PWD/gamebird_psx_motion.so"; fi
    if [[ -n ${QEMU:-} ]]; then
        "$QEMU" -cpu max -L "$RUNTIME" -E LD_LIBRARY_PATH="$PWD:$RUNTIME/lib" \
            -E LD_PRELOAD="$preload" ./frontend 144 "$enabled"
    else
        env LD_LIBRARY_PATH="$PWD" LD_PRELOAD="$preload" ./frontend 144 "$enabled"
    fi
done
echo "PASS 61 new pictures, redraw on repeats 12 and 24, immediate return to motion, 144 unfiltered callbacks without the helper"
