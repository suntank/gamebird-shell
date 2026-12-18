#!/usr/bin/env python3
"""Compare process lookup and TV polling in disposable fixtures. Run on Linux."""
import os
from pathlib import Path
import resource
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]
BASE = "53ce51d"


def previous(path):
    return subprocess.check_output(["git", "show", f"{BASE}:{path}"], cwd=ROOT, text=True)


def cpu_ms():
    usage = resource.getrusage(resource.RUSAGE_CHILDREN)
    return (usage.ru_utime + usage.ru_stime) * 1000


def run(work):
    # Compile only process discovery. Neither HUD entry point runs.
    old = previous("services/gbhud/main.cpp")
    if old.count('"/proc"') != 1:
        raise RuntimeError("unexpected baseline")
    (work / "before-hud.cpp").write_text(old.replace('"/proc"', '"processes"'))
    for variant in ("before", "after"):
        flags = ["-DBASELINE"] if variant == "before" else []
        subprocess.run(["c++", "-std=c++20", "-O3", "-DNDEBUG", "-ffunction-sections",
                        "-fdata-sections", "-Wl,--gc-sections", "-I", work, "-I", ROOT / "src",
                        "-I", ROOT / "services/gbhud", *flags, ROOT / "tools/handheld/hud_probe.cpp",
                        "-o", work / variant], check=True)
    for index in range(1, 158):
        path = work / "processes" / str(index)
        path.mkdir(parents=True)
        (path / "comm").write_text("example\n")
    for directory in ("gpio/gamebird-controls", "drm/card0", "drm/card1",
                      "drm/card0-SPI-1", "drm/card1-HDMI-A-1", "spi0.0/drm", "vc4"):
        (work / directory).mkdir(parents=True)
    for i, driver in enumerate(("spi0.0", "vc4")):
        (work / f"drm/card{i}/device").symlink_to(work / driver)
    (work / "drm/card0-SPI-1/status").write_text("connected\n")
    (work / "drm/card1-HDMI-A-1/status").write_text("disconnected\n")
    (work / "active.cfg").touch()
    for directory in ("profiles", "out"):
        shutil.copytree(ROOT / "config/retroarch-autoconfig", work / directory)

    path = "scripts/tv-mode-manager.sh"
    scripts = {"before": previous(path), "after": (ROOT / path).read_text()}
    for variant in ("before", "after", "after", "before"):
        source, _ = scripts[variant].split('\ncase "${1:---watch}" in\n', 1)
        script = source + """
drm_class=$PWD/drm
gpio_driver=$PWD/gpio
state_file=$PWD/tv
active_input_config=$PWD/active.cfg
autoconfig_source_dir=$PWD/profiles
autoconfig_destination_dir=$PWD/out
spi_device=$PWD/spi0.0
n=0
while [ "$n" -lt 60 ]; do
  apply_mode || true
  n=$((n+1))
done
"""
        start = cpu_ms()
        subprocess.run(["/bin/sh", "-ec", script], cwd=work, check=True)
        print(variant, "TV ms/check", round((cpu_ms() - start) / 60, 3), flush=True)
        subprocess.run([work / variant], cwd=work, check=True)


if __name__ == "__main__":
    if os.geteuid() == 0:
        raise SystemExit("Run as an ordinary user")
    with tempfile.TemporaryDirectory() as temp:
        run(Path(temp))
