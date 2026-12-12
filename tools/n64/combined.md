# Extreme-G with Fast Mode and the optimized Game Bird services

**Fast Mode accounted for the speedup.** On the Pi Zero 2 W, the combined
setup ran the 30-second Extreme-G demo in 30.04 seconds instead of 37.93
seconds on stock. That's 26.3% faster. Fast Mode alone took 30.00 seconds.
Adding the optimized services changed average speed by −0.12 percentage
points and did not improve frame spacing or audio.

| Extreme-G, US rev 0 | Runs | Speed | Slowest second | Frame gap p95 | ALSA underruns per run |
| --- | ---: | ---: | ---: | ---: | ---: |
| Stock | 2 | 79.10% | 48.00% | 66.19 ms | 117 |
| Fast Mode | 4 | 99.99% | 91.90% | 49.76 ms | 1.5 |
| Fast Mode + services | 4 | 99.87% | 91.64% | 49.88 ms | 2 |

In the previously slow track fly-through, stock averaged 64.81% with
38 underruns. Fast Mode alone averaged 99.81% and the combined setup
100.04%, with zero underruns in all eight Fast runs in that section.
Every full run submitted 900 frames and every five-second fly-through
submitted 150. All eight Fast boots still reported an underrun between
VI 3306 and 3320, just past the end of the fly-through. Four also had a
dropout near VI 2680. The full demo still falls short of clean audio.

**Mario Kart 64** stayed on its normal core. It averaged 92.04% with the
installed services and 92.43% with the candidates across two runs each.
Frame gap p95 went from 52.44 to 52.09 ms. All four runs submitted 261
frames with four underruns at identical VI positions. This small sample
shows no clear regression or meaningful speed gain.

The HUD and TV manager used less CPU. In the reverse Kart pair they
used 40 ticks over 43.32 seconds with the new code and 410 over 40.68
seconds with the installed services, about 0.9% versus 10.1% of one core.
These are service CPU costs over a whole batch, including startup and
reaped child processes at 100 ticks/s. They do not measure emulator CPU.
The SSH connection dropped during the second Fast-only batch. Both game
traces passed validation, but its final service counters were unavailable.
The closing stock control ran after reconnecting. All 14 traces passed checks
for ROM, settings, VI count and recorded metrics, with no DRM errors.
The original services were running under the same PIDs after cleanup.

[All 14 runs](combined.csv) · [Reversible test wrapper](services-run.sh)

## How the comparison worked

I used the Game Bird Pi Zero 2 W on Raspbian 13 armhf, HDMI disconnected.
The control was the installed RetroArch and lr-mupen64plus setup. Fast Mode
used the [Extreme-G release](results.md#extreme-g-on-the-zero-2-w) with renderer
batching and shader keys. The combined test ran that same core alongside the
new battery HUD and TV manager from `86a8f62`. The shell blocks while a game
runs, so startup artwork, input polling in the menu and menu redraws are
outside the measurement. The HUD uses the new controller watch while playing.
The separate Smash presenter stayed off.

The comparison used blank scratch saves, no input, the dynamic recompiler,
HLE RSP, GLES2 GLideN64, 320×240 internal resolution, a 4:3 fit on 240×240,
the 96 ms audio setting and the usual sync settings. The test did not add
frameskip or alter clocks. I checked the cartridge, core, configuration,
RetroArch and probe hashes, the port 1 controls and ALSA initialization
logs, and recomputed each window from its raw trace. No personal ROM or save
went into the results. The script disables network control during tests.

* Extreme-G US rev 0 uses 1,800 VI intervals after VI 2100 at 60 Hz.
  The five-second section is (3000, 3300], 15–20 seconds into the window.
  Its SHA-256 is `9e67bc574e40ef273759d587972655003d5213e625bfa68d3071dc9782d2071c`.
* Mario Kart 64 PAL rev 1 uses 600 intervals after VI 1000 at 50 Hz on
  the original core in both configurations. Its SHA-256 is
  `8d9d2a68bbc5e9512200cab281b6d98c1d49e1028c092e3fb821ae4076e1ce6d`.

Each pair of Extreme-G Fast runs starts with an empty key file and then
reuses 13 keys. The first pass tested installed services first and the
repeat reversed the order. Each configuration gets equal numbers of cold
and warm boots. The control boots bracketed the comparison. The table
uses arithmetic means of individual run metrics. Speed measures emulated
time divided by wall time. Pacing is the gap between nonempty frame
submissions. Neither game FPS nor panel refresh measures emulation speed.
ALSA errors are counts of PCM writes returning `-EPIPE`. A clean count
cannot establish sound quality by itself. This is a no-input demo test,
without listening, live racing or manual control checks.

## Repeat on the handheld

Leave the shell idle, HDMI disconnected and the controls untouched.
Use a trusted extracted [handheld build](../handheld/README.md), plus the
[Fast core](README.md#prepare-separate-arm-builds). Set `GB_HANDHELD_BUNDLE`
to the directory containing `bin/gbhud` and `scripts/tv-mode-manager.sh`.
Set `FAST`, `EXTREME` and `KART` to absolute local file paths.

Run as the normal Game Bird user from the branch root. The runner uses
noninteractive sudo to freeze and thaw the two installed services during
combined runs and to allocate a spare VT. It runs the candidate processes
unprivileged, with the TV manager's writable paths redirected to temporary
storage. The normal menu pauses for each batch and resumes on exit. The
script checks that the two services thawed. If power or a forced kill
interrupts testing, check `systemctl show -p FreezerState gbhud gamebird-tv-mode`
and use `sudo systemctl thaw gbhud.service gamebird-tv-mode.service` if still frozen.

```bash
set -euo pipefail
export GB_HANDHELD_BUNDLE
out=$(mktemp -d)
run_batch() {
    local name=$1 policy=$2 rom=$3
    shift 3
    bash tools/n64/services-run.sh "$policy" "$rom" "$out/$name" "$@" | tee "$out/$name.log"
    python3 tools/n64/compare.py "$out/$name"
}
stock=(--start 2100 --count 1800 --timeout 220 --modes baseline --repeats 1)
fast=(--start 2100 --count 1800 --timeout 220 --modes fast --fast-core "$FAST" --repeats 2)
kart=(--start 1000 --count 600 --timeout 160 --modes baseline --repeats 1)
run_batch ext-stock-a installed "$EXTREME" "${stock[@]}"
run_batch ext-a installed "$EXTREME" "${fast[@]}"
run_batch ext-b combined "$EXTREME" "${fast[@]}"
run_batch kart-a installed "$KART" "${kart[@]}"
run_batch kart-b combined "$KART" "${kart[@]}"
run_batch kart-c combined "$KART" "${kart[@]}"
run_batch kart-d installed "$KART" "${kart[@]}"
run_batch ext-c combined "$EXTREME" "${fast[@]}"
run_batch ext-d installed "$EXTREME" "${fast[@]}"
run_batch ext-stock-d installed "$EXTREME" "${stock[@]}"
for run in "$out"/ext-*/; do
    python3 tools/n64/compare.py "$run" --seconds 5
done
```

The first stock and Fast-only batches used `pi-run.sh` directly. The first
combined batches used the same service redirection and commands in a temporary
wrapper. The checked-in wrapper also prints process CPU ticks for the
installed services and aborts a display switch. It ran the reverse passes.

| File | SHA-256 |
| --- | --- |
| Original core | `81616bec8a0ca8c6edb7a6607d3bdef58bcfaa6119c06e0765a7960f32bc0d4f` |
| Fast core | `7289c36c90a7d6e77c221659ed2135267f37924ae092550fb35d2630584557d9` |
| Candidate HUD | `36b47ccbe8ea1285948d85f5262c9fa2264152dadc83048092d8010e3bd291b3` |
| Candidate TV manager, before path redirection | `6c744b367272bbe1c1cf96abaa1d80812dd5cd60d1e7b969cb97e88f62173071` |
