#!/bin/bash
# Run in scratch space, optionally under user-mode QEMU with ARM libraries.
set -euo pipefail
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
inc=$(realpath "${1:?usage: test.sh libretro-header-directory}")
export CC=${CC:-gcc}
dir=$(mktemp -d "$PWD/probe-test.XXXXXXXX")
cd "$dir"
export TMPDIR=$PWD
"$here/build.sh" "$inc"
flags=(-I"$inc" -Wall -Wextra -Wno-unused-parameter -Werror -O2 "$here/fixture.c")
"$CC" "${flags[@]}" -DFIXTURE_DSO -fPIC -shared -o fixture.so
"$CC" "${flags[@]}" -L. -l:fixture.so -ldl -pthread -o frontend
run() {
    local probe=${probe_name:-measure.so}
    if [[ -n ${QEMU:-} ]]; then
        "$QEMU" -cpu max -L "$RUNTIME" -E LD_LIBRARY_PATH="$PWD:$RUNTIME/lib" \
            -E GB_MEASURE_OFFLINE=1 -E GB_MEASURE_LOG="$PWD/$1" -E LD_PRELOAD="$PWD/$probe" \
            ./frontend "${@:2}"
    else
        env LD_LIBRARY_PATH="$PWD" GB_MEASURE_OFFLINE=1 GB_MEASURE_LOG="$PWD/$1" \
            LD_PRELOAD="$PWD/$probe" ./frontend "${@:2}"
    fi
}
run capture.jsonl
sha=$(sha256sum fixture.so | cut -c1-64)
python3 "$here/summary.py" capture.jsonl --require-av --expect-core "$sha" > result.json
python3 - <<'PY'
import json, pathlib
p=pathlib.Path("capture.jsonl")
assert p.stat().st_mode & 0o777 == 0o600
text=p.read_text()
assert "fixture" not in text and "/" not in text and len(text.splitlines()) >= 4
data=json.loads(pathlib.Path("result.json").read_text())
for key, expected in dict(run=120, emu_us=2200000, fps_milli=50000, source_hz=44100,
        min_latency_ms=128, buffer_reports=120, low_buffer=1, short_frames=120,
        sample_frames=1080, picture=90, dupes=30, mode_w=240, mode_h=240, mode_hz=60,
        swap=119, swap_failed=1, flip=119, flip_failed=1, drm_events=119, drm_failed=1,
        alsa_buffer_frames=4096, alsa_hz=48000, alsa_frames=1200, pcm=120, write_epipe=1,
        wait_epipe=1, avail_epipe=1, recover_epipe=2, recover_failed=1, underruns=2).items():
    assert data[key] == expected, (key, data[key], expected)
assert data["run_max_us"] >= 79000 and data["picture_gt50ms"] >= 1
print("PASS timing change, gap, dupes, async EGL/KMS, ALSA failures, callbacks, digest and privacy")
PY
sed '$d' capture.jsonl > incomplete
sed '2d' capture.jsonl > missing-window
for file in incomplete missing-window; do
    ! python3 "$here/summary.py" "$file" >/dev/null 2>&1 || exit 1
done
! python3 "$here/summary.py" capture.jsonl --expect-core invalid >/dev/null 2>&1 || exit 1
printf 'preserve\n' > sentinel
ln -s sentinel link
run link 6
run sentinel 6
grep -qx preserve sentinel
run fallback 60
python3 "$here/summary.py" fallback --expect-core "$sha" >/dev/null
echo "PASS interrupted and mismatched log rejection, no overwrite, symlink refusal, destructor fallback"
run unchanged.jsonl 144 0
probe_name=prefer.so run handheld.jsonl 144 1
python3 - <<'PY'
import json, pathlib
for name in ("unchanged.jsonl", "handheld.jsonl"):
    t = json.loads(pathlib.Path(name).read_text().splitlines()[-1])
    assert t["type"] == "total" and t["picture"] == 61 and t["dupes"] == 83
    assert t["sample_frames"] == 144 * 9 and t["alsa_frames"] == 144 * 10
print("PASS both probes preserve audio and counts, only handheld filters repeats and redraws every 12th still")
PY
