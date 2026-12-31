# RetroArch measurements on a spare Game Bird

This observes a single PS1 or SNES core in an isolated trial process on RC6. No inputs are generated. The probe does not change game options, governors, ALSA settings, display modes or power settings. It needs neither root nor a network connection.

[September and RC6 comparison](BASELINE.md)

## Build and test

Run these commands from a private scratch directory. Set `MEASURE` to this source directory and `INC` to the directory containing `libretro.h` in the RC6 RetroArch 1.20 source archive (`libretro-common/include`).

```sh
"$MEASURE/build.sh" "$INC" ./measure.so ./prefer.so
python3 -B "$MEASURE/../test-motion.py"
"$MEASURE/test.sh" "$INC"
CC=arm-linux-gnueabihf-gcc QEMU=/path/to/qemu-arm RUNTIME=/path/to/armhf-sysroot \
  "$MEASURE/test.sh" "$INC"
```

The default compiler for the library is `arm-linux-gnueabihf-gcc`. Tests build their own copy with the host compiler unless overridden. For QEMU, use the target dynamic loader, libc and OpenSSL 3 with dependencies in `$RUNTIME/lib`. Tests create a private subdirectory. They exercise concurrent presentation, changing frame rates, deliberate gaps and duplicate frames, short audio returns, distinct simulated underrun indications and recovery failures, log validation, untouched existing files and symlinks, plus normal and fallback shutdown. Host sensors are suppressed by `GB_MEASURE_OFFLINE=1` in the tests.

The build produces two probes. `measure.so` forwards every callback. The launcher selects `prefer.so` only for Test C with PCSX-ReARMed on the internal panel. This variant forwards each non-null picture immediately and one in twelve consecutive null repeat requests, so duplicates compete less often for the threaded display queue. Both probes count callbacks before filtering. During still scenes the reduced redraw rate may also affect overlay timers. The audio callback path is identical.

## Trial contract

The trial wrapper sets `LD_PRELOAD` to the absolute library path and `GB_MEASURE_LOG` to a new absolute path in a private directory **only for the RetroArch process**. Leave `GB_MEASURE_OFFLINE` unset on the Pi. Keep a single core, run-ahead and preemptive frames off, and avoid pause, menus, rewind and fast-forward. Run the same segment for the same amount of emulated action, with the same display, controls and power source. Alternate trial order and compare repeated runs. A long loading screen or menu remains part of measured wall time.

```sh
python3 "$MEASURE/summary.py" /path/to/trace.jsonl --expect-core "$CORE_SHA256" --require-av
```

The digest must be the lowercase SHA-256 of the selected library. A valid capture starts with the digest computed from the object providing `retro_run`, then one-second windows, a trailing partial window and final totals. Each completed line is flushed. Files are created exclusively with mode 0600. The summary rejects a missing digest, mismatched selection, missing windows, inconsistent totals, no video or core sound callbacks, or an interrupted run without totals. `--require-av` additionally needs successful ALSA writes, EGL swaps and KMS flips, so omit it on null video runs. Preserve the original JSONL when investigating an incomplete launch. The probe records numeric observations, the digest and an allowlisted governor name. It never logs content, file names, input events or audio samples.

## Reading the capture

| Fields | Meaning |
| --- | --- |
| `run`, `emu_us`, `wall_us`, `speed_pct` | Completed `retro_run` calls and the sum of their nominal durations, using the core's own AV timing including any accepted timing changes. Wall time runs from first core execution through the call to unload. 100% means the reported emulated clock kept pace. It cannot establish a game's internal frame rate. |
| `fps_milli`, `source_hz`, `width`, `height` | Last reported core timing and video callback dimensions. The summary's slowest second uses complete 1.00–1.10 second windows. |
| `picture`, `dupes`, `swap`, `flip`, `drm_events` | Separate non-null core submissions, null repeats, successful EGL swaps, accepted page flips and successful event-dispatch calls. Non-null pictures can contain unchanged pixels. None of these measures photons on the panel. |
| `*_p95_us`, `*_max_us`, `*_gt50ms` | Gaps between successive events of a given kind, assigned to the later event's window. p95 rounds up to 500 µs and clips at 200 ms. Maxima are unclipped. A missing percentile is −1. |
| `sample_frames`, `short_frames`, `pcm`, `alsa_frames` | Core stereo frames offered and declined, successful ALSA write count and actual output frames accepted. Resampling changes the frame totals. |
| `min_latency_ms`, `alsa_buffer_frames`, `alsa_hz` | Core latency request accepted by the frontend, last observed negotiated buffer size and PCM rate. A zero request uses the profile's default. |
| `buffer_reports`, `low_buffer` | Frontend buffer status callbacks while active, and how often they predicted a shortage. Zero callbacks means this signal was unavailable. |
| `underruns`, `recover_epipe` | RetroArch recovery attempts for ALSA `-EPIPE`. The summary returns null without successful PCM writes. One dropout can result in several indications. Never add the write, wait, availability and recovery counts together. The separate `recover_failed` counter records unsuccessful attempts. |
| `mode_w`, `mode_h`, `mode_hz`, `swap_interval`, `hdmi` | Last accepted KMS mode and EGL interval plus sampled HDMI connection. Connected HDMI alone does not establish the active display. A mode field of zero means unreported. |
| `cpu_khz`, `temp_mc`, `governor`, `throttled` | CPU0 scaling frequency and governor, thermal zone 0 millidegrees Celsius, and the Pi firmware's raw GET_THROTTLED mask including historical flags. The request uses a zero clear mask. Compare current bits and pre-existing history separately. Unavailable sensor readings are −1 or unknown. |

Timing hooks update in-memory counters. A separate thread takes snapshots, reads sensors and writes the log. The initial file hash precedes the timing interval. This instrumentation has finite cost. Compare both sides with the same probe and confirm the preferred result without instrumentation on the real handheld.
