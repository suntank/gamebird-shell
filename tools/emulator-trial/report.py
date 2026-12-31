#!/usr/bin/env python3
"""Print a narrow summary of test launches. Run on Linux with a spare data partition."""
import argparse
import json
from pathlib import Path
from summary import report

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("data_mount", type=Path)
opts = parser.parse_args()
shell = opts.data_mount / "gamebird-shell"
root = shell / "data/emulator-trial/results"
if not root.exists():
    retired = sorted(shell.glob(".retired-emulator-trial-*/emulator-trial/results"),
                     key=lambda path: path.stat().st_mtime)
    if not retired:
        raise SystemExit("No test results")
    root = retired[-1]
for count, run in enumerate(sorted(root.iterdir(), key=lambda p: p.stat().st_mtime), 1):
    if not run.is_dir() or run.name[:2] not in ("A-", "B-", "C-"):
        continue
    mode = run.name[0]
    shoulder = run / "data/shoulder.txt"
    if shoulder.exists():
        code = shoulder.read_text().split(" ", 1)[0]
        if code in ("310", "311", "312", "313"):
            print(f"Session {count} {mode} last shoulder EV_KEY {code}")
    attempts = sorted(run.glob("play-*"))
    if not attempts:
        print(f"Session {count} {mode} no frontend launches recorded")
    for order, folder in enumerate(attempts, 1):
        result = {"session": count, "mode": mode, "attempt": order}
        try:
            meta = json.loads((folder / "launch.json").read_text())
            for k in ("exit_code", "bytes", "zip_candidates", "possible_copier_header", "tv",
                      "rc6_header_mismatch", "method", "prefer_new_pictures",
                      "device", "l_x_minus", "l_x_plus", "l_y_minus", "l_y_plus", "r", "l2"):
                if type(meta.get(k)) in (bool, int):
                    result[k] = meta[k]
            for name in ("no bios", "bios file, crc32", "hle bios initialized", "failed to load content",
                         "unsupported", "firmware", "failed to open", "invalid header", "[error]"):
                if name in meta.get("markers", {}):
                    result[name] = True
            if meta.get("archive") in ("7z-frontend", "unsupported-compression", "unreadable-or-unsupported", "large", "encrypted"):
                result["archive"] = meta["archive"]
            if meta["core"].startswith("mupen64plus"):
                result["n64"] = True
            else:
                lines = (folder / "trace.jsonl").read_text().splitlines()
                rows = [json.loads(line) for line in lines]
                report_data = report(rows, meta["selected_sha256"], False)
                try:
                    report(rows, meta["selected_sha256"], True)
                    result["av_observed"] = True
                except ValueError:
                    result["av_observed"] = False
                result.update(report_data)
        except (OSError, ValueError, KeyError, TypeError, AttributeError, OverflowError):
            result["incomplete"] = True
        print(json.dumps(result, sort_keys=True))
