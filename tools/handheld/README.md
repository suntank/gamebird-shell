# Game Bird handheld performance

Tested on the Pi Zero 2 W, Raspbian 13 armhf, with the 240×240 RGB565
`panel-mipi-dbid` on `/dev/fb1`. Code revisions were `53ce51d` and `86a8f62`
on `codex/n64-fast-mode`. The installed shell, services, controller profiles,
ROMs and saves stayed in place. No clocks or emulator settings changed.

| Measurement on the handheld | Before | After |
| --- | ---: | ---: |
| Unchanged controller check, median of 16 | 204.869 ms | 0.0175 ms |
| First Home draw, median of 5 fresh processes | 146.84 ms | 12.80 ms |
| Peak RSS of that replay process | 15,248 KiB | 11,260 KiB |
| Home animation, median SPI bytes | 2,419,431 | 1,102,311 |
| Browser animation, median SPI bytes | 2,419,431 | 2,129,511 |
| TV manager CPU per fixture poll | 90.73 ms | 3.41 ms |
| HUD lookup CPU, idle fixture | 6.10 ms | 2.68 ms |
| HUD lookup CPU, active fixture | 6.49 ms | 0.04 ms |

The largest pause was closing extra evdev descriptors during discovery every
second. The shell and HUD now watch for input device changes. They still scan on
initialization, forced refresh, a change or a failed watch. The passive probe
found the same built-in controls and HDMI input both ways. It never read key
events. Directory changes were tested with fixtures. Physical controller swaps,
HDMI cable changes and audio quality were not tested.

The first-draw timer covers `DrawHome` with warm OS file caches. All ten
frame CRCs were `b02128e8`. Missing, corrupt or stale wallpaper data falls back
to the original PNG. The service numbers use CPU time on the Pi with 157 mock
processes, five copied profiles and simulated connectors. They exclude sleep
and are specific to the work measured. New or missing profiles are detected
each poll. Existing files get compared on startup, a mode switch or every
30 polls. HDMI and GPIO checks still run every second.

The panel replay alternated full and changed-row copies over three pairs per
scene. Each run includes an initial full write plus 60 animation frames at
25 ms intervals, with no skipped submissions. All 720 framebuffer comparisons
passed. No deadline misses, SPI errors or timeouts were recorded. Comparing
rows costs some CPU. Median copy times rose from 77 to 158 µs on Home and
80 to 153 µs in the browser. The driver coalesces writes. SPI bytes measure
bus use only. The test does not establish visible frame rate, button latency or game speed.
Only the native 16-bit MIPI DBI panel compares rows. The first frame and
return from a game force a repaint. TV scaling stays unchanged.

## Reproduce from a separate checkout

Use a fresh build directory. On the Pi, use one compile job to limit memory.
The supplied ARM archive was cross-built with GCC 13 against the Pi's libraries
and Raspbian's mutex-based libstdc++ shared-pointer ABI. These commands use
the installed native compiler instead.

```sh
out=$(mktemp -d)
cmake -S . -B "$out/build" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build "$out/build" -j1 --target gbshell gbhud menu_replay pack_wallpaper handheld_test menu_feedback_test shell_flow_test
"$out/build/handheld_test"
"$out/build/menu_feedback_test"
"$out/build/shell_flow_test"
"$out/build/gbshell" --version
python3 tools/handheld/services.py
```

The service comparison needs git history through `53ce51d`. It runs 60
consecutive TV checks per batch and 31 timed process lookups after warmup
in each state. It never runs the service entry points.

To compare passive controller refreshes, leave the same devices connected.
Each probe runs eight checks. Repeat the pair in reverse order.

```sh
mkdir "$out/base"
git archive 53ce51d src | tar xf - -C "$out/base"
for src in "$out/base/src" src; do
  c++ -std=c++20 -O3 -DNDEBUG -I"$src" tools/handheld/input_refresh.cpp \
    "$src/platform/input_evdev.cpp" "$src/core/time.cpp" "$src/core/logging.cpp" \
    -o "$out/input_refresh"
  "$out/input_refresh"
done
```

The factory menu uses the built-in background. To compare a custom wallpaper
with and without caching, set `$wallpaper` to a square PNG you own, at
least 240 pixels across. Run the uncached case first in a fresh directory.

```sh
mkdir -p "$out/plain/assets/ui" "$out/plain/assets/system-art"
cp "$wallpaper" "$out/plain/assets/ui/systemback.png"
cp assets/system-art/apps-icon.png "$out/plain/assets/system-art/"
(cd "$out/plain" && "$out/build/menu_replay" --first-draw)
"$out/build/pack_wallpaper" "$out/plain/assets/ui/systemback.png"
(cd "$out/plain" && "$out/build/menu_replay" --first-draw)
```

## Test the SPI panel

Run over SSH as the handheld user only while the menu is idle. Leave HDMI
disconnected and avoid pressing buttons during the replay. It pauses the
menu, keeps the original framebuffer in memory, presents synthetic menus,
restores the original pixels and resumes the same process on exit. Allow
about 25 seconds. No service is installed or enabled.

```sh
python3 tools/handheld/panel.py "$out/build/menu_replay" 3
```

## Using the ARM test archive

Extract into an empty temporary directory. From the extracted
`gamebird-handheld-armhf` directory, run the following checks. The last
command uses the live display as described above.

```sh
sha256sum -c SHA256SUMS
./bin/gbshell --version
./bin/menu_replay --first-draw
python3 tools/handheld/panel.py ./bin/menu_replay 3
```

The archive contains candidate binaries, the manager script, artwork for
the replay and measurements. It runs without installation. The
normal services continue to use their existing files when the replay ends.
