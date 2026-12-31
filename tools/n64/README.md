# N64 Fast Mode

[Pi results and verified launch path](results.md) · [Measured runs](runs.csv)

[Fast Mode with optimized Game Bird services](combined.md) covers the
Extreme-G comparison, Mario Kart regression check and repeatable commands.
The [scripted Extreme-G race](race.md) starts a single-player event with
opponents and measures speed and audio after the countdown.

The shell and `gblaunch` automatically select Fast Mode from the cartridge
header on uncompressed big-endian US revision 0 images. Install the matching
ARM build beside the original `mupen64plus_libretro.so` in the RetroArch cores
directory. Each profile works independently.

| Game | Required file | Optimization |
| --- | --- | --- |
| Extreme-G | `mupen64plus_gbfast_libretro.so` | GLideN64 GLES2 draw batching and shader prewarming |
| Army Men – Sarge’s Heroes | `gamebird_n64_spi.so` | Original core, SPI panel updates limited to changed pixels |
| Super Smash Bros. | `gamebird_n64_spi.so` | [SPI presenter](#smash-on-the-built-in-panel) with the original core |

Automatic mode keeps the standard emulator for other games, archives and
unrecognized revisions. Some audio underruns remain in the measurements.
The standalone candidate is benchmark-only.

## Trying other games

In this review build, open Launch Options for Nintendo 64 or an individual
game. Select **Core → N64 Fast Mode** and **Save Override**. A game can
override the system setting with **Standard**. Choose **Auto** at the
system level or **Inherit** at the game level and save to undo just the core
selection. Clearing an override also discards its audio and resolution choices.

Fast Mode uses separate saves. Selecting the previous mode restores access to
its saves. If the selected profile is missing, the standard core runs.
Game-specific choices take priority over the system. No other system gets
the N64 option. With a recognized Smash or Army Men cartridge the launcher
keeps the original core and uses the SPI presenter. For unlisted games the
menu option also tries this presenter if installed. This limits transfers
on the built-in panel and leaves game rendering alone. The presenter falls
back to normal page flips on an unsupported display. If the library is
absent on a custom installation, unlisted titles can still use the alternate
core and per-game shader cache. Only the matching Extreme-G revision uses
its special triangle batching. Speed, visuals and audio still need checking
per game. Archives do not expose a raw header for automatic selection.

On a Zero 2 W with the built-in panel, Army Men US revision 0 (cartridge
CRC pair `862c0657 8dfd896d`) improved from 49.7% to 96.7% emulated speed
in high-cadence windows. These were separate physical runs using the Fast
core and the original core with SPI, respectively. The latter completed
1,353 successful atomic display commits with zero failures. The player
confirmed the menu music and gameplay. The result does not establish the
same gain for other titles.

On the built-in pad, a direction assigned to the left stick no longer also
presses the corresponding N64 D-pad button. Rear R maps to Z. For D-pad
titles, starting the shell with `GAMEBIRD_N64_DIGITAL=1` disables automatic
stick synthesis without removing a custom mapping. External sticks are
unaffected.

## Use or undo

Build the launcher (`cmake -S . -B build && cmake --build build -j2`).
For Extreme-G, [build the release core](#prepare-separate-arm-builds) and install
it with the profile filename. Use the original core's directory if it differs
from the example. Set `ID` to the game's numeric catalog ID to check the
selection and run from a console with the display free.

```bash
install -m 755 "$work/release/mupen64plus_libretro.so" ~/.config/retroarch/cores/mupen64plus_gbfast_libretro.so
./build/gblaunch --db ./data/catalog.db --game-id "$ID" --show-effective --dry-run
./build/gblaunch --db ./data/catalog.db --game-id "$ID" --fresh
```

For the big-endian Extreme-G US rev 0 cartridge only, prefix the Fast
launch command with `GAMEBIRD_N64_FAST_AUDIO_MS=144` to try a larger ALSA
buffer. This leaves the sample rate, resampling and sync settings alone.
The extra 48 ms of queue capacity can delay sound and does not eliminate
every race dropout. Omit the variable to keep the normal 96 ms setting.

To return to normal play, choose **Standard** in the
game's or system's **Launch options** and save the override. Clear the core
override to restore automatic selection. A load failure after exec returns to
the menu without retrying. Use trusted, matching ARM builds. The file check
cannot verify ABI compatibility.

For development, `--n64-fast` requests Fast Mode for an individual launch.
Setting `GAMEBIRD_N64_FAST_ROM` to one exact `games.path` in the shell and
helper environment limits Fast Mode to that path. Both methods can request
the patched core on untested cartridges. Set `GAMEBIRD_N64_FAST_CORE` to
test a different release build or `GAMEBIRD_N64_SPI` to test a custom
SPI presenter. Unset the variables after testing.

The patched core starts with independent SRAM, manual slots, Continue and
`combiner.keys` in the existing per-game/core Continue tree. Changing the core
file identity also changes that directory. No automatic save migration.
For isolated checks use the runner below, since a normal play session updates
last-played and can write saves for whichever core was selected.

### Smash on the built-in panel

Use the original installed core, the branch's current `gblaunch` and the local
big-endian US rev 0 .z64. Build the library on the Pi with the existing
GBM and libdrm development files. Use a private work path without spaces or
colons. Set `ID` to the catalog ID for Smash.

```bash
work=$(mktemp -d)
cc -shared -fPIC -O3 -Wall -Wextra -Werror -I/usr/include/libdrm \
   tools/n64/spi.c -o "$work/spi.so" -ldl -lgbm -ldrm -pthread
install -m 755 "$work/spi.so" ~/.config/retroarch/cores/gamebird_n64_spi.so
./build/gblaunch --db ./data/catalog.db --game-id "$ID" --show-effective --dry-run
./build/gblaunch --db ./data/catalog.db --game-id "$ID" --fresh
```

Only the Fast launch of the matching header gets the library in the emulator
process. Leave `LD_PRELOAD` unset. An existing preload, a missing library or a
different cartridge bypasses this option. The presenter requires a 240×240
XRGB8888 GBM surface, the SPI panel driver and an atomic primary plane with
`FB_DAMAGE_CLIPS`. Unsupported paths keep regular page flips. Smash Fast
uses its own SRAM and Continue directory even though the core stays the
same. It never uses the Extreme-G shader cache. No boot, SPI clock or driver
changes are required.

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

## Smash verification

Run the same isolated harness as above with the US rev 0 Smash image in
`SMASH`, the PAL Master Quest image in `QUEST` and the library in
`$work/spi.so`. Only the earlier comparison and profiling steps require the
Extreme-G release core in `fast` and source archive in `lr`. Use
unique output directories. All timed passes use no input and start from
blank saves. The survey covers 2,100 VI intervals from VI 300. The paired
comparison focuses on the first 900 of those intervals.

```bash
run64() { bash tools/n64/pi-run.sh "$@"; }
survey=(--start 300 --count 2100 --repeats 1 --timeout 210)
run64 "$SMASH" "$work/smash-scan" "${survey[@]}" --modes baseline
run64 "$QUEST" "$work/quest-scan" "${survey[@]}" --modes baseline
scene=(--start 300 --count 900 --timeout 150)
run64 "$SMASH" "$work/smash-sync" "${scene[@]}" --repeats 1 --modes baseline vsync-off
run64 "$SMASH" "$work/smash-previous" "${scene[@]}" --repeats 1 --modes fast --fast-core "$fast"
DRAW_PROFILE=1 bash tools/n64/profile-lr.sh "$lr" "$work/detail" profile
run64 "$SMASH" "$work/smash-profile" "${scene[@]}" --repeats 1 --modes baseline \
    --profile --lr "$work/detail/mupen64plus_libretro.so"
python3 tools/n64/draw_profile.py "$work/smash-profile/1-baseline"
spi=(--spi "$work/spi.so")
run64 "$SMASH" "$work/smash-display" "${scene[@]}" "${spi[@]}" --modes baseline fast --repeats 2
python3 tools/n64/compare.py "$work/smash-display" --seconds 5
run64 "$SMASH" "$work/smash-native" "${scene[@]}" "${spi[@]}" --check-video
run64 "$SMASH" "$work/smash-long" "${survey[@]}" "${spi[@]}" --modes fast
run64 "$SMASH" "$work/smash-save" "${spi[@]}" --save-check fast --timeout 90
run64 "$KART" "$work/kart-spi" --start 1000 --count 600 --modes baseline --repeats 1
run64 "$EXTREME" "$work/extreme-spi" --start 2100 --count 1800 --modes fast --fast-core "$fast" --repeats 1
```

The runner checks the exact ROM hash and preloads the presenter only for
Fast. Stock always uses the installed display path. The probe traces nonempty
core callbacks, accepted frontend flip requests, successful atomic commits
and DRM event handling separately. There can be one in-flight frame across
the window boundary. These counters do not measure physical LCD scanout.

In untimed `--check-video` mode the probe additionally rebuilds a 240×240
image using only the changed pixels inside each requested damage rectangle.
It compares the reconstructed image against each full GBM buffer and waits
for the worker before ending the VI. A mismatch, missing commit, invalid
rectangle or fallback fails verification.
