#!/usr/bin/env python3
"""Validate a probe session before reporting it. Never reproduce paths or arbitrary strings."""
import argparse
import json
import re
import sys

CHANNELS = ("run", "picture", "swap", "flip", "pcm")
COUNTS = ("dupes swap_failed flip_failed drm_events drm_failed sample_frames short_frames "
          "alsa_frames write_epipe wait_epipe avail_epipe recover_epipe recover_failed "
          "buffer_reports low_buffer").split()
COUNTS += list(CHANNELS) + [key + "_gt50ms" for key in CHANNELS]
METRICS = ("elapsed_us wall_us emu_us fps_milli source_hz width height mode_w mode_h mode_hz "
           "swap_interval min_latency_ms alsa_buffer_frames alsa_hz cpu_khz temp_mc "
           "throttled hdmi").split()
METRICS += [channel + suffix for channel in CHANNELS for suffix in ("_p95_us", "_max_us")]
GOVERNORS = {"unknown", "performance", "ondemand", "conservative", "powersave", "schedutil", "userspace"}


def require(ok):
    if not ok:
        raise ValueError


def speed(row):
    return round(100 * row["emu_us"] / row["wall_us"], 2)


def report(records, expected=None, require_av=False):
    header, *windows, total = records
    require(header["type"] == "start" and header["version"] == 1 and windows)
    digest = header["core_sha256"]
    require(re.fullmatch("[a-f0-9]{64}", digest))
    require(not expected or digest == expected)
    require(total["type"] == "total")
    for row in [*windows, total]:
        require(row["governor"] in GOVERNORS)
        require(all(type(row[k]) is int and row[k] >= 0 for k in COUNTS))
        require(all(type(row[k]) is int and row[k] >= -1 for k in METRICS))
        require(row["wall_us"] >= 0 and row["emu_us"] >= 0)
        require(row["short_frames"] <= row["sample_frames"])
        require(row["low_buffer"] <= row["buffer_reports"])
        require(row["recover_failed"] <= row["recover_epipe"])
    elapsed = 0
    for row in windows:
        elapsed += row["wall_us"]
        require(row["type"] == "window" and row["elapsed_us"] == elapsed)
    require(0 < elapsed == total["elapsed_us"] == total["wall_us"])
    require(total["run"] and total["fps_milli"] > 0 and total["emu_us"] > 0)
    require(total["picture"] > 0 and total["sample_frames"] > 0)
    require(all(sum(w[k] for w in windows) == total[k] for k in COUNTS))
    require(abs(sum(w["emu_us"] for w in windows) - total["emu_us"]) <= len(windows))
    for prefix in CHANNELS:
        key = prefix + "_max_us"
        require(max(w[key] for w in windows) == total[key])
    if require_av:
        require(total["alsa_frames"] and total["swap"] and total["flip"])
    # Ignore the trailing fractional interval in the slowest-second statistic.
    full = [w for w in windows if 1_000_000 <= w["wall_us"] <= 1_100_000]
    throttle = [w["throttled"] for w in windows if w["throttled"] >= 0]
    bits = 0
    for flags in throttle:
        bits |= flags
    return {
        "core_sha256": digest, "speed_pct": speed(total),
        "slowest_second_pct": min(map(speed, full), default=None),
        "underruns": total["recover_epipe"] if total["pcm"] else None,
        "sensor_max_temp_mc": max(w["temp_mc"] for w in windows),
        "sensor_min_cpu_khz": min((w["cpu_khz"] for w in windows if w["cpu_khz"] >= 0), default=-1),
        "sensor_max_cpu_khz": max(w["cpu_khz"] for w in windows),
        "sensor_throttle_bits": bits if throttle else -1,
        "sensor_governors": sorted({w["governor"] for w in windows}),
        **{k: total[k] for k in COUNTS + METRICS},
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture")
    parser.add_argument("--expect-core", help="Expected lowercase SHA-256 of the core binary")
    parser.add_argument("--require-av", action="store_true", help="Require ALSA, EGL and KMS activity")
    args = parser.parse_args()
    try:
        with open(args.capture, encoding="ascii") as f:
            records = [json.loads(line) for line in f]
        print(json.dumps(report(records, args.expect_core, args.require_av), separators=(",", ":")))
    except (OSError, ValueError, KeyError, TypeError, OverflowError):
        print("Missing, incomplete or mismatched trial capture.", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
