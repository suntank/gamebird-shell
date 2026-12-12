# Extreme-G race on Game Bird

**The opening pack still runs below real time.** A 144 ms audio buffer
reduced ALSA underrun reports from 36 to 22 on a cold start and from 38
to 19 with prepared shaders. It adds 48 ms of buffer capacity, which can
delay sound. The 95th percentile frame gap increased in both pairs. The
larger buffer is optional. It is not a fix for the underlying slowdown.

All boots used Fast Mode and the test HUD and TV manager on the actual
handheld. Each row is one run of the same 30 emulated seconds from GO.
The first two columns describe the only intended settings differences.

| Shader keys | Audio | Speed | Slowest second | Frame gap p95 | ALSA underruns | In pack |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Empty | 96 ms | 91.99% | 69.05% | 48.47 ms | 36 | 29 |
| Empty | 144 ms | 92.48% | 69.14% | 50.81 ms | 22 | 19 |
| 39 | 96 ms | 93.47% | 77.26% | 47.99 ms | 38 | 31 |
| 39 | 144 ms | 93.95% | 74.89% | 51.70 ms | 19 | 16 |

With 39 keys and 144 ms, the pack averaged 85.02% speed. The 30-second
race window took 31.93 seconds. The small changes in average speed are
inconclusive. No listening test was performed.

The original no-input demo with 144 ms still logged two underruns at
VI 2692 and 2808, at 99.66% average speed. The [previous 96 ms
runs](combined.md) averaged two. Mario Kart 64 on its normal core with
the test services averaged 92.03% in one check, with four underruns,
261 submissions and a 52.09 ms p95 gap, consistent with prior runs.

[Measurements](race.csv) · [Launch and undo](README.md#use-or-undo)

## Try the audio setting

With this branch's rebuilt launcher, set `ID` to the Extreme-G game ID and
`FAST` to the existing [Fast core build](README.md#prepare-separate-arm-builds).
Run from the project root on a free console. This is normal play with
independent Fast saves. Use the benchmark below for disposable saves.

```bash
GAMEBIRD_N64_FAST_AUDIO_MS=144 GAMEBIRD_N64_FAST_CORE="$FAST" \
    ./build/gblaunch --db ./data/catalog.db --game-id "$ID" --n64-fast --fresh
```

Only the big-endian Extreme-G US rev 0 header, a successful Fast core
selection and the exact value `144` enable this session override. Omit
the audio variable for 96 ms. The regular launch and fallback stay unchanged.

## Reproduce the race

Use the [isolated service runner](combined.md#repeat-on-the-handheld) on the Pi
Zero 2 W with HDMI disconnected. Set `GB_HANDHELD_BUNDLE`, `FAST`, `EXTREME`
and `KART` as in that report. The same two local cartridges, core builds,
service hashes and display settings apply. Each invocation starts from
power-on emulation in a new temporary home with blank saves. The benchmark
accepts only the tested US rev 0 SHA-256 for the race. No ROM, save or screen
capture belongs in the results.

The input hook drives port 1 inside the pinned libretro core. It uses Start
and A to select single-player Extreme Contest, Atomic, Novice with the default
bike, then holds Z from VI 1990. No steering, braking or further button
presses. Separate screen checks showed the countdown, moving opponents,
changes of position, a speed reading over 150 and an advancing timer. The
bike also brushes the walls. This tests the opening of a race under load.
It cannot establish full-lap performance, physical button feel or audible
quality. Timing runs do no screen readback.

Score (2280, 4080] at 60 VI/s, starting on GO. The pack window (2580, 3180]
covers seconds 5–15. Speed is emulated time divided by elapsed wall time.
Pacing uses the gaps between nonempty video submissions. Each full race
submitted 900 frames, with 900 accepted flips and no recorded flip errors.
Internal resolution stayed at 320×240, fitted to 240×180 on the 240×240 SPI
panel. Sync, resampling and CPU clocks were unchanged. No frameskip was added.

```bash
set -euo pipefail
export GB_HANDHELD_BUNDLE
out=$(mktemp -d)
run() {
    local name=$1
    shift
    bash tools/n64/services-run.sh combined "$EXTREME" "$out/$name" \
        --timeout 240 --repeats 1 "$@" | tee "$out/$name.log"
}
race=(--extreme-race --start 2280 --count 1800)
fast=(--modes fast --fast-core "$FAST")
run race96 "${race[@]}" "${fast[@]}"
run race144 "${race[@]}" "${fast[@]}" --fast-audio-ms 144
warm=(--warm-from "$out/race96")
run warm96 "${race[@]}" "${fast[@]}" "${warm[@]}"
run warm144 "${race[@]}" "${fast[@]}" "${warm[@]}" --fast-audio-ms 144
run demo144 --start 2100 --count 1800 "${fast[@]}" --fast-audio-ms 144
bash tools/n64/services-run.sh combined "$KART" "$out/kart" \
    --start 1000 --count 600 --modes baseline --repeats 1 --timeout 240
python3 tools/n64/compare.py "$out/warm96" --seconds 5
python3 tools/n64/compare.py "$out/warm144" --seconds 5
```

Warm runs copy only the prior 39 combiner keys into a fresh batch. Their
SHA-256 was `1a2fc198ecbe5246be5a31c93ac450531d679d5e7a3fc4e00e36d7e06b80a7b6`.
ALSA used four periods and 4,608 or 6,912 frames of capacity at 48 kHz.
An underrun is an ALSA `-EPIPE` report. Its count cannot measure the duration
of a gap or substitute for listening.

## What cost time

For the ten seconds with the pack, display lists took 67.53% of the profiled
wall time, including 24.47% inside GL draws. The average was 396.5 draws per
list. A 279 ms VI at 2637 included 117 ms building shaders. Preparing known
shaders before play reduced the longest timed stall from 283 to 159 ms at
96 ms, but the pack still exceeded the frame budget. Requesting
`mesa_glthread=true` in the warmed Fast process at 144 ms gave 94.01% and
19 underruns, effectively the same as leaving it unset.

Run this separately using the [pinned source archive](README.md#prepare-separate-arm-builds)
in `lr`. Profiling overhead makes this boot unsuitable for speed comparisons.

```bash
DRAW_PROFILE=1 bash tools/n64/profile-lr.sh "$lr" "$out/profile" batch-profile
run prof --extreme-race --start 2280 --count 960 --profile --prewarm \
    --modes baseline --lr "$out/profile/mupen64plus_libretro.so"
python3 tools/n64/draw_profile.py "$out/prof/1-baseline" --start 2580 --count 600
```

## Image check and rejected experiment

I tried rejecting back-facing triangles before submitting them to GL
when all three vertices were inside the clip region and had no screen
XY override. The experimental build logged 29 underruns and 94.63%
speed with 39 keys and 96 ms. I excluded it from the launcher and
the comparison table. Its warm race produced different pre-swap RGBA
checksums from stock on 426 of 900 frames, starting at VI 2601.
Every VI index still matched. These checks alone cannot attribute the
differences to that change.

GLideN64 normally seeds noise textures from wall time. The updated race
image check fixes the core's random seed at 64 on both verification boots.
It preserves noise and leaves all timed boots and gameplay alone. In the
fixed-seed retry, 73 of the first 296 frames still differed for the
candidate. The connection dropped during verification. I could not confirm
pixel parity for the existing Fast build in this race. Its earlier
[demo check](results.md#extreme-g-on-the-zero-2-w) covers a different scene.

To verify a Fast build separately from performance measurement, use this
command after preparing the race keys above. A mismatch returns an error
and leaves both ordered lists in the two result files.

```bash
run verify "${race[@]}" --check-video --fast-core "$FAST" "${warm[@]}" --fast-audio-ms 144
```
