#!/usr/bin/env python3
"""Exercise host gblaunch with a scratch catalog, fake files and private kit paths."""
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile

here = Path(__file__).resolve().parent
config = here.parents[1] / "config"
launch = Path(sys.argv[1]).resolve()
motion = "/usr/local/lib/gamebird/gamebird_psx_motion.so"
core = "/home/gamebird/.config/retroarch/cores/pcsx_rearmed_libretro.so"
target = "/home/gamebird/gamebird-shell/config"
template = json.loads((config / "systems.d/psx.json").read_text())["launch_template"]
with tempfile.TemporaryDirectory(dir=Path.cwd()) as temp:
    root = Path(temp)
    lib = root / "motion.so"
    subprocess.run([here / "build.sh", lib], env=dict(os.environ, TMPDIR=temp, CC="gcc"), check=True)
    db = root / "catalog.db"
    subprocess.run([launch, "--db", db, "--validate-all"], check=True, capture_output=True)
    (root / "input").write_text("input")
    fake = root / "retroarch"
    fake.write_text('''#!/usr/bin/python3
import os, re, sys
from pathlib import Path
args = sys.argv
assert args.count("--appendconfig") == 1
cfg = [Path(s) for s in args[args.index("--appendconfig") + 1].split("|")]
assert 'audio_latency = "64"' in cfg[1].read_text()
old = cfg[1].with_name("retroarch-pcsx-rearmed-options.cfg").read_text()
active = os.environ["APPLY"] == "1"
assert os.environ.get("LD_PRELOAD", "") == os.environ["EXPECTED"]
if active:
    assert cfg[-1].name == "pcsx-handheld.cfg" and cfg[-2].name == "session.cfg"
    text = cfg[-1].read_text()
    for setting in ['global_core_options = "true"', 'game_specific_options = "false"', 'config_save_on_exit = "false"']:
        assert setting in text
    path = Path(re.search('core_options_path = "(.*)"', text)[1])
    assert path.parent == cfg[-2].parent
    opts = path.read_text()
    assert sorted(opts.splitlines()) == sorted(old.replace('frameskip_type = "auto"', 'frameskip_type = "disabled"').splitlines())
    path.write_text("simulate core rewrite")
else:
    assert cfg[-1].name == "session.cfg" and all(p.name != "pcsx-handheld.cfg" for p in cfg)
''')
    fake.chmod(0o755)
    for case in ("panel", "tv", "missing", "preloaded", "different-core", "other-system"):
        command = template.replace(core, "/tmp/input") if case == "different-core" else template
        system = "other" if case == "other-system" else "psx"
        with sqlite3.connect(db) as conn:
            conn.execute("DELETE FROM games")
            conn.execute("INSERT OR REPLACE INTO systems VALUES (?,?,?,?,?)",
                         (system, system, ".cue", "retroarch", command))
            conn.execute("INSERT INTO games (id,system_id,path,filename,title,sort_title,size_bytes,mtime) VALUES (?,?,?,?,?,?,?,?)",
                         (1, system, "/tmp/input", "fixture.cue", "Fixture", "Fixture", 5, 0))
        cmd = ["bwrap", "--ro-bind", "/", "/", "--proc", "/proc", "--dev", "/dev",
               "--tmpfs", "/run", "--tmpfs", "/home", "--tmpfs", "/usr/local/lib",
               "--bind", root, "/tmp", "--ro-bind", launch, "/tmp/gblaunch",
               "--ro-bind", config, target, "--ro-bind", root / "input", core,
               "--ro-bind", root / "input", "/run/gamebird-retroarch-input.cfg",
               "--chdir", "/tmp", "--setenv", "PATH", "/tmp:/usr/bin:/bin",
               "--setenv", "HOME", "/tmp", "--setenv", "TMPDIR", "/tmp",
               "--unsetenv", "LD_PRELOAD", "--setenv", "APPLY", str(int(case == "panel"))]
        expected = motion if case == "panel" else ""
        if case != "missing":
            cmd += ["--ro-bind", lib, motion]
        if case == "tv":
            cmd += ["--ro-bind", root / "input", "/run/gamebird-tv-mode"]
        if case == "preloaded":
            expected = "/tmp/motion.so"
            cmd += ["--setenv", "LD_PRELOAD", expected]
        cmd += ["--setenv", "EXPECTED", expected, "/tmp/gblaunch", "--db", "/tmp/catalog.db",
                "--game-id", "1", "--psx-dualshock", "--fresh"]
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=20)
        assert not proc.returncode, (case, proc.stdout, proc.stderr)
        assert not list((root / "continue").glob("*/run-*"))
        print("PASS", case)
