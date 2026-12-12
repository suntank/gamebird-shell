# Game Bird N64 test report

**Keep stock as the default.** No tested configuration sustained full speed
with clean audio in the slow scene. No accessible local GoldenEye cartridge
was found. Banjo-Kazooie reproduced stutter on the handheld. Mario Kart 64
came from local storage outside the live catalog. No game was downloaded.

## Results on the Zero 2 W

[Commands](README.md#reproduce-on-the-handheld) · [All measured passes](runs.csv)

Ranges show individual runs, with one value for the slowest rolling second
across each set. Stock includes the initial measurement and both comparison
orders. Fast uses two independent cold/warm pairs. Frame intervals are p95.

| Game | Build | Runs | Speed % | Worst second % | VI p95 ms | Frame p95 ms | ALSA errors | SDL starved |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Banjo | Stock | 3 | 98.52–99.61 | 87.42 | 45.75–46.75 | 69.62–72.67 | 3–4 | — |
| Banjo | Fast cold | 2 | 96.81–98.82 | 86.57 | 45.47–45.95 | 69.54–71.75 | 3–6 | — |
| Banjo | Fast warm | 2 | 97.27–98.53 | 81.01 | 45.34–45.86 | 70.30–70.59 | 4–5 | — |
| Banjo | Standalone | 1 | 81.52 | 68.76 | 72.88 | 120.36 | 0 | 40 |
| Kart | Stock | 3 | 91.50–92.13 | 45.75 | 45.45–45.82 | 52.13–53.29 | 4 | — |
| Kart | Fast cold | 2 | 91.76–91.84 | 46.65 | 45.51–45.67 | 52.60–53.12 | 4 | — |
| Kart | Fast warm | 2 | 93.54–93.62 | 52.03 | 45.89–46.00 | 51.88–52.44 | 3 | — |
| Kart | Standalone | 1 | 71.94 | 42.46 | 70.53 | 86.83 | 0 | 137 |

Warm Kart cut the longest VI gap from 488–500 ms on stock to 347 ms
and had one fewer ALSA error each time. Banjo still stuttered and its
worst second actually slowed down. Neither result warrants a default change.

The same no-input intro transitions were timed from a fresh boot of each
cartridge. Counts are one-based VI intervals. These short runs include static
screens and scene cuts. They establish reproducible stalls, with limited
evidence about racing or sustained gameplay. Content alignment is by boot
and VI, without frame-by-frame visual verification.

| Game | Header | VI interval | SHA-256 of local image |
| --- | --- | --- | --- |
| Banjo-Kazooie | E rev 0, 60 Hz | (900, 1500] | `59875835b9a5128bb0054315a7f929e2071c2001e528d70bf543e1d6680e6eff` |
| Mario Kart 64 | P rev 1, 50 Hz | (1000, 1600] | `8d9d2a68bbc5e9512200cab281b6d98c1d49e1028c092e3fb821ae4076e1ce6d` |

Speed is the number of emulated vertical interrupts divided by nominal region Hz and
elapsed monotonic seconds, expressed as a percentage. The pinned core yields
once per `new_vi()` to `retro_run`. Standalone is probed at the VI event.
Worst second uses the slowest rolling 60 or 50 VI intervals. Frame pacing
measures nonempty libretro video callbacks or standalone GL swap submissions.
Game rendering cadence, panel refresh and actual SPI transfers are separate.
Audio counts ALSA `-EPIPE` returns on wait/write with active writes. Audio-SDL
also counts starved mixer callbacks and sync pauses. These are separate
signals. A zero device count alone cannot certify clean sound.

## Racing demos

[Reproduction commands](README.md#racing-demos) · [Per-run measurements](runs.csv)

Each US game ran for 1,800 VI intervals (30 seconds of game time).
After locating the sequences with separate screen samples, I disabled
capture and ran stock, Fast cold, Fast warm, then stock again. All four
boots started with blank saves and no input. Only the second Fast boot
reused combiner settings. The samples showed the 4:3 frame inside the square
output. Wave Race adds its own bars during the demo. These are opening
sequences, so the results do not predict performance on every course.

| Game | Header | VI interval | SHA-256 of local image |
| --- | --- | --- | --- |
| Extreme-G | E rev 0 | (2100, 3900] | `9e67bc574e40ef273759d587972655003d5213e625bfa68d3071dc9782d2071c` |
| Wave Race 64 | E rev 1 | (1800, 3600] | `f35d2423ebcb86eaf86fa935b613c7532b123a7bc50fb74996984c3b02fc3999` |

| Game | Core / pass | Speed | Worst second | Frame gap p95 | Submissions | ALSA errors |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Extreme-G | Stock 1 | 78.15% | 47.56% | 68.55 ms | 900 | 119 |
| Extreme-G | Fast cold | 79.34% | 48.02% | 65.85 ms | 900 | 116 |
| Extreme-G | Fast warm | 79.70% | 48.13% | 65.03 ms | 900 | 111 |
| Extreme-G | Stock 2 | 79.48% | 47.66% | 64.60 ms | 900 | 115 |
| Extreme-G | Stock + GL thread request | 79.74% | 48.39% | 64.57 ms | 900 | 110 |
| Wave Race 64 | Stock 1 | 100.19% | 97.07% | 68.99 ms | 600 | 0 |
| Wave Race 64 | Fast cold | 100.14% | 93.86% | 67.22 ms | 600 | 1 |
| Wave Race 64 | Fast warm | 100.17% | 97.65% | 66.56 ms | 600 | 0 |
| Wave Race 64 | Stock 2 | 100.17% | 97.06% | 68.75 ms | 600 | 0 |

**Extreme-G** showed the clearest slowdown in the track fly-through.
During VI (3000, 3300] stock averaged 64.79% and 65.80%, warm Fast
averaged 65.80%, and all three recorded 36 ALSA errors each. Preparing
13 shader settings did little for this sustained slowdown. The second
stock pass also had slightly better p95 frame spacing than warm Fast.
Mesa logged the `mesa_glthread=true` override in the separate diagnostic
pass. A thread sample showed the same two tasks as stock, so an additional
GL worker was unconfirmed. The small difference from stock is inconclusive.

**Wave Race 64** was already near real time on stock during the Dolphin
Park buoy and ramp sequence. Both stock passes and the warm Fast pass had
zero measured ALSA errors. Fast cold had one. All four submitted exactly
600 frames over 1,800 VIs, consistent with 20 game frames per emulated
second. This is a useful regression check. It provides no evidence of
rescuing a slow scene. Leave both games on stock.

## What changed

* Disabling vsync left 3 and 4 ALSA errors on stock. Raising Banjo's buffer to
  128 ms still left 2, with extra latency. Fast Mode retains the original sync,
  96 ms buffer, graphics options and audio quality.
* Standalone used ARM dynarec requested via `--emumode 2`, HLE RSP,
  Glide64mk2 GLES2 with frameskip compiled out, 4:3 aspect mode 0,
  fullscreen 240×240 output, SDL KMSDRM and Audio-SDL sync with
  `src-sinc-fastest`. No separate fixed internal resolution was established.
  It starved the mixer and the Kart log reported a `gl_FragDepth` shader error.
  The first Kart pass used keyboard fallback. The repeat used GameBird Controls.
* In the unpatched profile, a 43.7 ms fragment shader compile/link at Banjo
  VI 979 fell inside an 87 ms display-list call just before an underrun.
  Shader builds took 0.64% of the window overall, display lists 8.16%,
  video callbacks 12.55% and EGL swaps 0.28%. These timers overlap.
  [One GLideN64 patch](prewarm.patch) replays up to 64 previously seen
  combiner settings through the original shader path before the first VI.
  It costs startup time and cannot help unseen shaders. Hardware lighting
  disables the experiment. No shader builds occurred inside the instrumented
  warm Banjo window, yet underruns remained at VI 1089 and 1134. Kart's
  transition near VI 1469 also retained a long stall.

## Verified launch and hardware

The live SQLite system template matched [n64.json](../../config/systems.d/n64.json).
`gbshell` delegates to `gblaunch`, which resolves overrides and appends a private
play-session configuration. The normal command before those additions is

```bash
retroarch --appendconfig '/home/gamebird/gamebird-shell/config/retroarch-gamebird.cfg|/home/gamebird/gamebird-shell/config/retroarch-n64.cfg|/run/gamebird-retroarch-input.cfg' -L /home/gamebird/.config/retroarch/cores/mupen64plus_libretro.so "$ROM"
```

* Raspberry Pi Zero 2 W Rev 1, Raspbian 13 trixie armhf (32-bit),
  `6.12.47+rpt-rpi-v7` armv7l, ondemand governor. Post-run throttling flag 0x0.
* RetroArch 1.20.0+dfsg-2+b1, [pinned lr-mupen64plus](../../docs/third-party/lr-Mupen64Plus.md)
  (installed SHA-256 matches), ARM new dynarec, NEON, HLE RSP configured,
  GLideN64 GLES2. [N64 options](../../config/retroarch-mupen64plus-options.cfg)
  and log geometry agree on 320×240, 4:3. Threaded video requested.
  `gl` → EGL/KMS → Mesa 25.0.7-2+rpt3 VC4 V3D 2.1 → DRM SPI-1
  panel-mipi-dbi-spi, 240×240 nominal 60 Hz. Target fit is 240×180 with
  30-pixel bars, unverified visually. The menu uses fb1. Audio uses ALSA
  hw:0,0, S16, 48 kHz, 4608 frames, configured resampler quality 0.
* Timings ran the actual emulators with private config, options and game
  copies and the active Game Bird append chain, bypassing launcher bookkeeping.
  Profile builds and release used ARM hard-float GCC/G++ 13 cross builds
  with the Pi headers/libraries, `platform=rpi3-mesa` and `-marm`.
  Standalone core and audio were built on the Pi. UI and other plugins
  were cross-built with `-marm -mcpu=cortex-a53 -mfpu=neon-fp-armv8`.
  The documented native build combines these steps and was not run end to end.
* Both RetroArch cores recognized linuxraw GameBird Controls on port 1
  (Select 6 + Start 7 to exit). Each wrote disposable 296960-byte Kart SRAM
  and successfully reloaded its own auto state. No personal saves were used.
  Physical button response, visual effects and listening checks remain open.
