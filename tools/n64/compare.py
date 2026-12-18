#!/usr/bin/env python3
"""Compare matching bench.py runs in CSV, optionally in fixed emulated-time blocks."""
import argparse
import csv
import json
from pathlib import Path
import sys

import bench


def rows(batch, seconds=0):
    paths = sorted(batch.glob("[0-9]*-*/result.json"))
    if not paths:
        raise ValueError(f"No runs under {batch}")
    reference = None
    for path in paths:
        run = json.loads(path.read_text())
        if run["host_smoke"] or "metrics" not in run:
            raise ValueError(f"Expected a complete hardware run in {path}")
        start, count = run["start"], run["count"]
        hz = run["rom"]["hz"]
        identity = (run["rom"]["sha256"], hz, start, count, run.get("replay"))
        if reference is not None and reference != identity:
            raise ValueError(f"Cartridge, replay or VI window mismatch in {path}")
        reference = identity
        size = seconds * hz if seconds else count
        if start <= 0 or count <= 0 or hz not in (50, 60):
            raise ValueError(f"Invalid timing metadata in {path}")
        if seconds < 0 or count % size:
            raise ValueError("Block duration must divide the measured window exactly")
        lines = (path.parent / "events.txt").read_text().splitlines()
        indices = [i for i, line in enumerate(lines) if line.startswith("V ")]
        standalone = run["mode"] == "standalone"
        full = bench.summarize(lines, start, count, hz, standalone, False)
        if any(full[k] != run["metrics"][k] for k in
               ("speed_pct", "slowest_second_pct", "vi_ms", "submitted_frames",
                "submission_ms", "alsa_epipe", "sdl_starved_callbacks")):
            raise ValueError(f"Trace and recorded metrics disagree in {path}")
        display = ("flip_requests", "atomic_commits", "drm_events", "drm_errors")
        if any(full[k] != run["metrics"].get(k) for k in display if k in run["metrics"]):
            raise ValueError(f"Trace and recorded display counts disagree in {path}")

        for pos in range(start, start + count, size):
            # Share only the boundary VI. The left endpoint is excluded by summarize.
            end = pos + size
            block = lines[indices[pos - 1]:indices[end - 1] + 1]
            m = bench.summarize(block, 1, size, hz, standalone, False, allow_static=True) if seconds else full
            yield dict(game=run["rom"]["title"], run=path.parent.name,
                       keys_at_boot=run.get("preload_keys"), start_vi=pos, end_vi=end,
                       speed_pct=m["speed_pct"], slowest_second_pct=m["slowest_second_pct"],
                       p95_vi_ms=m["vi_ms"]["p95"], submissions=m["submitted_frames"],
                       p95_submit_ms=m["submission_ms"] and m["submission_ms"]["p95"],
                       **{key: m[key] for key in display},
                       alsa_epipe=m["alsa_epipe"],
                       sdl_starved=m["sdl_starved_callbacks"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("batch", type=Path, help="one output directory from bench.py")
    parser.add_argument("--seconds", type=int, default=0, help="emulated seconds per block (0 = whole window)")
    args = parser.parse_args()
    try:
        data = list(rows(args.batch, args.seconds))
    except (OSError, ValueError, KeyError) as error:
        parser.error(str(error))
    writer = csv.DictWriter(sys.stdout, fieldnames=data[0], lineterminator="\n")
    writer.writeheader()
    writer.writerows(data)


if __name__ == "__main__":
    main()
