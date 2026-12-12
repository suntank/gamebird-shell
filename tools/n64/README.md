# Experimental N64 Fast Mode

[Pi results and verified launch path](results.md) · [Measured runs](runs.csv)

Keep using normal play by default. The experimental core batches GLideN64
draw calls for **Extreme-G US rev 0** on the Game Bird GLES2 path. It also
moves some shader work to startup on subsequent boots of the selected game.
Some audio underruns remain. Select **only Extreme-G** when trying this
build. Leave Mario Kart on the installed core. The standalone candidate is
benchmark-only.

## Use or undo

Build the branch's launcher (`cmake -S . -B build && cmake --build build -j2`)
and a separate release core as below. No install step is required. From the
Game Bird project directory on a console with the display free, set `ID` to the
game's numeric catalog ID and check the effective core first.

```bash
export GAMEBIRD_N64_FAST_CORE="$work/release/mupen64plus_libretro.so"
./build/gblaunch --db ./data/catalog.db --game-id "$ID" --n64-fast --show-effective --dry-run
./build/gblaunch --db ./data/catalog.db --game-id "$ID" --n64-fast --fresh
```

For the branch's menu and helper together, instead set
`GAMEBIRD_N64_FAST_ROM` to **one exact** `games.path` string in their environment
for that session. Continue follows the selected core. The optional default
core location is `mupen64plus_gbfast_libretro.so` beside the original.
An unavailable file, unsupported template or explicit core override keeps the
normal launch. A load failure after exec returns to the menu without retrying.
Use trusted, matching ARM builds. The file check cannot verify ABI compatibility.

Omit `--n64-fast` and `unset GAMEBIRD_N64_FAST_ROM GAMEBIRD_N64_FAST_CORE`
before starting the next session to revert. No catalog setting changes.
The experimental core starts with independent SRAM, manual slots, Continue and
`combiner.keys` in the existing per-game/core Continue tree. Changing the core
file identity also changes that directory. No automatic save migration.
For isolated checks use the runner below, since a normal play session updates
last-played and can write saves for whichever core was selected.

## Prepare separate ARM builds

Use an armhf development machine or scratch directory with space for source
and objects. Requires Bash, Python 3.11+, GCC/G++, make, patch, pkg-config,
zlib, minizip, libpng, SDL2, SDL2_net, GLES2/EGL and libsamplerate development
files. The probe uses glibc 2.34+. Use fresh, unpacked source trees for
standalone. Only emulator sources are needed. Never put games in the checkout.

```bash
work=$(mktemp -d)
lr="$work/lr.tgz"
curl -fL https://codeload.github.com/RetroPie/mupen64plus-libretro/tar.gz/3d195fc025c99d0d644bc30742431b65b5f5b7e5 -o "$lr"
# The builder checks the archive digest before extraction.
bash tools/n64/profile-lr.sh "$lr" "$work/release" release
bash tools/n64/profile-lr.sh "$lr" "$work/profile" profile
bash tools/n64/profile-lr.sh "$lr" "$work/prewarm" prewarm

mkdir "$work/src"
for item in core:f82b37bf audio-sdl:8f372a0 ui-console:3ad5cbb input-sdl:2129e94 rsp-hle:ca917ce video-glide64mk2:a07050d; do
    component=${item%:*}
    mkdir "$work/src/$component"
    curl -fL "https://codeload.github.com/mupen64plus/mupen64plus-$component/tar.gz/${item#*:}" -o "$work/$component.tgz" || exit 1
    tar -xzf "$work/$component.tgz" --strip-components=1 -C "$work/src/$component"
done
m="$work/standalone"
bash tools/n64/build-pi.sh "$work/src" "$m"
fast="$work/release/mupen64plus_libretro.so"
```

See [distribution notes](../../docs/third-party/lr-Mupen64Plus.md) for the
pinned original. These scripts never install a core. The `profile`, `prewarm`
and `batch-profile` builds include timers. Use `shader-only` for the previous
Fast Mode or `release` for the current one, both without timers.
The standalone builder instruments disposable copies of core and audio,
adds the GameBird SDL mapping, and builds UI, input, RSP and graphics separately.

For the tested cross build, set `sdk` to a staging directory with the Pi
development headers and armhf link libraries. With the same archive above,
the following produced the measured release SHA-256
`7289c36c90a7d6e77c221659ed2135267f37924ae092550fb35d2630584557d9`.

```bash
CFLAGS="-I$sdk" CXXFLAGS="-I$sdk" LDFLAGS="-L$sdk" \
CC=arm-linux-gnueabihf-gcc CXX=arm-linux-gnueabihf-g++ \
    bash tools/n64/profile-lr.sh "$lr" "$work/arm-release" release
```

For the measured mixed standalone build, the Pi ran
`python3 tools/n64/instrument.py --gles "$work/src/core" "$work/src/audio-sdl" "$m/measured"`.
The other four components used the same source preparation and make options
as `build-pi.sh`, with the following cross environment and extra make arguments.

```bash
export CFLAGS="-marm -mcpu=cortex-a53 -mfpu=neon-fp-armv8 -I$sdk -I$sdk/SDL2"
export CXXFLAGS="$CFLAGS" LDFLAGS="-L$sdk -Wl,--allow-shlib-undefined"
for component in ui-console input-sdl rsp-hle video-glide64mk2; do
    make -C "$m/$component/projects/unix" -j4 all APIDIR="$work/src/core/src/api" \
        CC=arm-linux-gnueabihf-gcc CXX=arm-linux-gnueabihf-g++ HOST_CPU=armv7l \
        OPTFLAGS=-O3 USE_GLES=1 HIRES=0 USE_FRAMESKIPPER=0 SDL_CFLAGS="-I$sdk/SDL2" \
        SDL_LDLIBS=-lSDL2 LIBPNG_CFLAGS="-I$sdk" LIBPNG_LDLIBS=-lpng16
done
```

## Reproduce on the handheld

From SSH as the menu user, leave the menu idle, HDMI disconnected, and don't
press buttons. Run from the branch checkout with `work`, `m`, `fast` above
pointing at the staged scratch files. Supply **local** raw .z64, .n64 or .v64
paths in `BANJO` and `KART`. Use a fresh results directory each time.
`pi-run.sh` temporarily stops the idle menu, uses sudo for a spare VT,
drops privileges for the benchmark and resumes the menu on exit. It requires
`openvt`, `setpriv`, noninteractive sudo and the installed Game Bird configs.
Each process gets a private ROM copy, HOME, options, save and state paths.
Only timings, metadata, logs and optional combiner keys survive. The save
check instead exits gracefully twice with a scratch SRAM file and automatic state.
If the menu exits or restarts during testing, discard the interrupted batch
and run again in a fresh directory when the handheld is idle.

```bash
run64() { bash tools/n64/pi-run.sh "$@"; }
compare64() {
    local rom=$1 name=$2 start=$3
    local common=(--start "$start" --count 600 --timeout 130)
    run64 "$rom" "$work/$name-ab" "${common[@]}" --modes baseline vsync-off --repeats 1
    run64 "$rom" "$work/$name-m" "${common[@]}" --modes standalone --repeats 1 \
        --m64 "$m/mupen64plus" --measured "$m/measured" --plugins "$m/plugins" --data "$m/data"
    run64 "$rom" "$work/$name-prof" "${common[@]}" --modes baseline --repeats 1 \
        --profile --lr "$work/profile/mupen64plus_libretro.so"
    run64 "$rom" "$work/$name-w" "${common[@]}" --modes baseline --repeats 2 \
        --profile --lr "$work/prewarm/mupen64plus_libretro.so" --prewarm
    run64 "$rom" "$work/$name-final" "${common[@]}" --modes fast --fast-core "$fast" --repeats 2
    run64 "$rom" "$work/$name-pair" "${common[@]}" --modes baseline fast --fast-core "$fast" --repeats 2
}
compare64 "$BANJO" banjo 900
compare64 "$KART" kart 1000
run64 "$BANJO" "$work/banjo-buffer" --start 900 --count 600 --modes buffer-128 --repeats 1
for mode in buffer-128 vsync-off; do
    run64 "$BANJO" "$work/test-$mode" --start 900 --count 600 --modes "$mode" --repeats 2 \
        --profile --lr "$work/prewarm/mupen64plus_libretro.so" --prewarm
done
run64 "$KART" "$work/save-check" --save-check baseline --timeout 90
run64 "$KART" "$work/saves-fast" --save-check fast --fast-core "$fast" --timeout 90
```

For a local GoldenEye cartridge, first locate and confirm a repeating no-input
slow scene on stock, then call `compare64 "$GOLDENEYE" goldeneye "$START_VI"`
with its one-based starting VI. Verify scene alignment on both emulators.
Never compare unrelated states, revisions, regions, or different demo sequences.

Each run logs argv, file hashes, header, mode, timing summary and trace with
monotonic nanoseconds. A new output directory starts with no combiner keys.
Repeated passes share only this per-ROM key list. Mode order rotates each
pass. For a promotion decision repeat longer in-game windows and verify
physical controls, audio, image, and effects on-device. Averages alone cannot
establish full speed. Missing probes are unknown. Desktop `--host` runs are
smoke tests only.

## Racing demos

For the [Extreme-G and Wave Race 64 tests](results.md#racing-demos), use
the exact NTSC images listed there. Set `EXTREME` and `WAVE` to the raw
cartridge paths on the Pi. The local Wave Race archive contained a single
8 MiB .z64. For that archive only, extract to the private work directory
with `unzip -p "$WAVE_ZIP" '*.z64' > "$work/wave.z64"` and set
`WAVE="$work/wave.z64"`. Keep saves and the original ZIP outside the test
directory. These tests need only the installed core and `fast` from above.
Use a fresh directory for each batch, no input and no screen capture.

```bash
sha256sum "$EXTREME" "$WAVE"
for game in extreme wave; do
    if [ "$game" = extreme ]; then rom="$EXTREME"; start=2100
    else rom="$WAVE"; start=1800; fi
    bash tools/n64/pi-run.sh "$rom" "$work/$game-race" --modes baseline fast \
        --start "$start" --count 1800 --fast-core "$fast" --repeats 2 --timeout 240
    python3 tools/n64/compare.py "$work/$game-race"
    python3 tools/n64/compare.py "$work/$game-race" --seconds 5 > "$work/$game-blocks.csv"
done
bash tools/n64/pi-run.sh "$EXTREME" "$work/extreme-gl" --modes glthread \
    --start 2100 --count 1800 --repeats 1 --timeout 240
```

The last command requests `mesa_glthread=true` in one stock-core process.
It leaves RetroArch's separate `video_threaded` setting untouched.
`compare.py` checks the ROM hash, region rate, start, length and recorded
metrics against each batch's raw traces. A blank interval means fewer than
two frame submissions in a block. Missing audio data stays blank. For the
paired tests `1-fast` starts empty and `2-fast` reuses combiner keys.
The second round runs Fast first. CSV rows are grouped by round and mode.

## Extreme-G verification

Use the racing demo command above with the current release for a paired run.
The follow-up used the original two stock traces and a fresh pair of Fast
boots. These commands reproduce that pair, the independent image check,
and the Mario Kart regression test. Keep the same display and controllers
connected for all runs.

```bash
scene=(--start 2100 --count 1800 --timeout 240)
bash tools/n64/pi-run.sh "$EXTREME" "$work/extreme-vblank" "${scene[@]}" --modes vsync-off --repeats 1
bash tools/n64/pi-run.sh "$EXTREME" "$work/extreme-rc" "${scene[@]}" --modes fast --fast-core "$fast" --repeats 2
python3 tools/n64/compare.py "$work/extreme-rc" --seconds 5
bash tools/n64/pi-run.sh "$EXTREME" "$work/extreme-pixels" "${scene[@]}" --check-video --fast-core "$fast"
bash tools/n64/pi-run.sh "$KART" "$work/kart-batch" --start 1000 --count 600 --timeout 160 \
    --modes baseline fast --fast-core "$fast" --repeats 2
python3 tools/n64/compare.py "$work/kart-batch"
bash tools/n64/pi-run.sh "$KART" "$work/kart-scratch" --save-check fast --fast-core "$fast" --timeout 90
bash tools/n64/pi-run.sh "$EXTREME" "$work/extreme-scratch" --save-check fast --fast-core "$fast" --timeout 90
```

`--check-video` compares ordered (VI, CRC32) pairs from the 240×240 RGBA
back buffer immediately before each EGL swap. Run only on the handheld SPI
display. Readback stalls the GPU, so this mode saves checksums in place of
performance scores. It cannot check physical scanout or scenes outside the
selected window.

For nested renderer measurements, build these cores separately with the
same toolchain as the release. Use a fresh output path each time.

```bash
for variant in profile batch-profile; do
    DRAW_PROFILE=1 bash tools/n64/profile-lr.sh "$lr" "$work/draw-$variant" "$variant"
    bash tools/n64/pi-run.sh "$EXTREME" "$work/trace-$variant" "${scene[@]}" \
        --modes baseline --repeats 1 --profile --lr "$work/draw-$variant/mupen64plus_libretro.so"
    python3 tools/n64/draw_profile.py "$work/trace-$variant/1-baseline" --start 3000 --count 300
done
```

The timers aggregate calls per display list, including time in nested calls.
Their percentages overlap. Use them to locate expensive operations and verify
call counts. Take speed and audio numbers from uninstrumented cores.
