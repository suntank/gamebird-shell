#!/usr/bin/env python3
"""Check the child process selected by the trial runner without launching a game."""
import os
from pathlib import Path
import runpy
import subprocess
import tempfile
from unittest.mock import patch

trial = Path(__file__).resolve().parent
run_game = runpy.run_path(str(trial / "run-core"))["run_game"]

with tempfile.TemporaryDirectory() as temp:
    root = Path(temp)
    pad = root / "input.cfg"
    pad.write_text("")
    base = {"HOME": temp, "GB_TRIAL_INPUT": str(pad)}
    for mode in "ABC":
        for tv in (False, True):
            for name in ("pcsx_rearmed", "bsnes_mercury_performance", "mednafen_supafaust",
                         "mupen64plus", "mupen64plus_gbfast"):
                core = root / (name + "_libretro.so")
                core.touch()
                n64 = name.startswith("mupen")
                child_env = dict(base, LD_PRELOAD="/existing/spi.so") if n64 else base
                record = {"mode": mode}
                with patch.dict(os.environ, child_env, clear=True), \
                     patch.object(Path, "exists", autospec=True, return_value=tv) as screen, \
                     patch.object(subprocess, "Popen") as spawn:
                    child = spawn.return_value.__enter__.return_value
                    child.stdout, child.returncode = [], 0
                    assert run_game(["-L", str(core), str(pad)], root, record) == 0
                    screen.assert_called_once_with(Path("/run/gamebird-tv-mode"))
                    env = spawn.call_args.kwargs["env"]
                    selected = name == "pcsx_rearmed" and mode == "C" and not tv
                    assert record.get("prefer_new_pictures", False) == selected
                    if n64:
                        assert env == child_env
                    else:
                        assert env["LD_PRELOAD"] == str(trial / ("prefer.so" if selected else "measure.so"))
                        assert env["GB_MEASURE_LOG"] == str(root / "trace.jsonl")
                    assert dict(os.environ) == child_env
print("PASS 30 mode, display and core combinations. Only handheld PCSX in Test C filters repeats.")
