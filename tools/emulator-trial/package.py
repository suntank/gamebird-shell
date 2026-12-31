"""Assemble exactly three private Apps entries, without modifying the RC6 payload."""
import hashlib
import json
from pathlib import Path
import shutil
import sys

trial = Path(__file__).resolve().parent
project = trial.parents[1]
build, out = map(lambda a: Path(a).resolve(), sys.argv[1:3])
dest = out / "payload"
apps = dest / "apps"
kit = dest / "data/emulator-trial"
out.mkdir()
kit.mkdir(parents=True)
apps.mkdir()
shutil.copyfile(trial / "install.py", out / "install.py")
shutil.copyfile(trial / "launch.py", kit / "launch.py")
shutil.copyfile(trial / "snes/options.cfg", kit / "supafaust.cfg")
shutil.copyfile(trial / "measure/summary.py", out / "summary.py")
shutil.copyfile(trial / "report.py", out / "report.py")


def digest(f):
    return hashlib.sha256(f.read_bytes()).hexdigest()


def executable(to, content):
    to.write_bytes(content)
    to.chmod(0o755)


for mode, label in (("A", "RC6"), ("B", "Emulators"), ("C", "Alternate")):
    executable(apps / f"Test {mode} {label}.sh",
               ("#!/bin/sh\nexec /usr/bin/python3 -IB "
                f"/home/gamebird/gamebird-shell/data/emulator-trial/launch.py {mode}\n").encode())
# The normal boot script resolves the connected framebuffer. Reuse its logic
# while passing only the private shell executable and its own arguments.
display = (project / "scripts/gbshell-start.sh").read_text()
display, rest = display.split('exec "$shell_dir/build/gbshell"', 1)
if not rest.startswith(' --presenter fbdev --fbdev "$fbdev" $tv_arg'):
    raise RuntimeError("Revisit framebuffer arguments")
executable(kit / "display", (display + 'app=$1\nshift\nexec "$app" --presenter fbdev '
                              '--fbdev "$fbdev" $tv_arg "$@"\n').encode())
for name, source in [("baseline", build / "arm-a/gbshell"), ("candidate", build / "arm-b/gbshell"),
                     ("gblaunch", build / "arm-b/gblaunch"), ("run-core", trial / "run-core"),
                     ("measure.so", build / "measure/measure.so"),
                     ("prefer.so", build / "measure/prefer.so"),
                     ("bsnes_mercury_performance_libretro.so",
                      build / "snes/corrected/bsnes_mercury_performance_libretro.so"),
                     ("mednafen_supafaust_libretro.so", build / "snes/mednafen_supafaust_libretro.so")]:
    executable(kit / name, source.read_bytes())
requirements = {
    "/usr/bin/retroarch": "808c6e1df929d85a02942eeacc5f009e03874f469a50c32deb1d10fe45494cd9",
    "/home/gamebird/gamebird-shell/build/gblaunch": "2c38df2a8be2b37d73b87760dfd8b1ab29fdb66859600e6f8cd7ac03fb9d1de5",
    "/home/gamebird/gamebird-shell/build/gblibd": "b3775bb7d17ded8c9923a1d2b6cf30894f248c096738e109036a19dbade098f3",
    "/usr/lib/arm-linux-gnueabihf/libretro/bsnes_mercury_performance_libretro.so":
        "673dd5ecc491a61b449c1aab0ad78d35d34aa06f8771b7b36ddb108770db11ec",
    "/home/gamebird/.config/retroarch/cores/pcsx_rearmed_libretro.so":
        "54000ce46dc260cfa05a665829cad123e79a0a21c18dd946b91e6d87fc891c99",
    "/home/gamebird/.config/retroarch/cores/mupen64plus_libretro.so":
        "913668c19115dc9467fe28a79983610688718ae79b9b04daeec061365ef59ca1",
    "/home/gamebird/.config/retroarch/cores/mupen64plus_gbfast_libretro.so":
        "a4b9130f320858b3ad05dfb96ba1ac5c6f16d716a2e4a6fb4bda68eb38fd8c1f",
    "/home/gamebird/.config/retroarch/cores/gamebird_n64_spi.so":
        "7fd2ee376e4478aa5b390f658072764d5b71a9564bb1062fa79ed76151a7b0da",
}
(kit / "requires.json").write_text(json.dumps(requirements, sort_keys=True, indent=2) + "\n")
for name in ["defaults.pi.json", "retroarch-tv-input.cfg", "retroarch-gamebird.cfg",
             "retroarch-pcsx-rearmed-options.cfg", "retroarch-mupen64plus-options.cfg",
             "retroarch-bsnes-options.cfg", *[f"retroarch-{key}.cfg" for key in ("snes", "psx", "n64")],
             *[f"systems.d/{key}.json" for key in ("snes", "psx", "n64")]]:
    (kit / "rc6" / name).parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(project / "config" / name, kit / "rc6" / name)
for driver, names in {"linuxraw": ["GameBird Controls", "Logitech Gamepad F310", "Microsoft X-Box 360 pad"],
                      "udev": ["Logitech Gamepad F310", "Microsoft X-Box 360 pad"]}.items():
    for device in names:
        rel = Path("retroarch-autoconfig") / driver / (device + ".cfg")
        (kit / "rc6" / rel).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(project / "config" / rel, kit / "rc6" / rel)
defaults = kit / "rc6/defaults.pi.json"
defaults.write_text(defaults.read_text().replace('"show_diagnostics": true', '"show_diagnostics": false'))
if digest(defaults) != "0579d193a96f358fbd506464de03c1ce8b291f84212bd066489e44d12b5b09d9":
    raise RuntimeError("Defaults differ from RC6 on-card settings")
source = out / "source"
source.mkdir()
for name in ["bsnes-mercury-gamebird.tar.xz", "supafaust-642d1d1.tar.gz", "upstream/COPYING", "upstream/libretro.h"]:
    shutil.copyfile(build / "snes" / name, source / Path(name).name)
for name in ["snes/build-supafaust.sh", "snes/README.md", "snes/BSNES.md", "snes/build-bsnes.sh", "snes/bsnes-header.patch",
             "measure/measure.c", "measure/prefer.c", "measure/build.sh", "measure/README.md", "measure/BASELINE.md",
             "session.patch", "build.sh", "package.py"]:
    (source / name).parent.mkdir(exist_ok=True)
    shutil.copy(trial / name, source / name)
if digest(source / "bsnes-mercury-gamebird.tar.xz") != "f7c27f3c59ded3816dce6a0e5cd82e186c9b0dbe6e6190cbe3611be6e31faf8e":
    raise RuntimeError("Unexpected bsnes source archive")
if digest(kit / "bsnes_mercury_performance_libretro.so") != "f4dcfee72acd7155b6cd5f3fb2e8a96bc3bd2e54eb60cb52cb2f5c02e57c1939":
    raise RuntimeError("Unexpected patched bsnes build")
if digest(source / "supafaust-642d1d1.tar.gz") != "257b3e3d5c6a1db16b9fe8d3b6fff956732df7d8c8b0a4865ca6d6534fc9145c":
    raise RuntimeError("Unexpected SNES source archive")
if digest(kit / "mednafen_supafaust_libretro.so") != "1ee427ebb97b48a963d89e0449debad1a536358a8117a8055a87d02d6780179c":
    raise RuntimeError("Unexpected SNES build")
manifest = {str(f.relative_to(dest)): digest(f) for f in dest.rglob("*") if f.is_file()}
(out / "payload.json").write_text(json.dumps(manifest, sort_keys=True, indent=2) + "\n")
manual = (trial / "README.md").read_text().replace("(measure/README.md)", "(source/measure/README.md)")
(out / "README.md").write_text(manual)
for name in ["measure/test.sh", "measure/fixture.c", "measure/summary.py", "snes/make-probe.py",
             "snes/test-snes.c", "snes/options.cfg", "build-menu-test.py", "menu-test.cpp", "test-archives.py", "test-motion.py"]:
    shutil.copy(trial / name, source / name)
shutil.copyfile(build / "measure/libretro-common/include/libretro.h", source / "measure/libretro.h")
for name in ["launch.py", "install.py", "report.py", "run-core", "README.md"]:
    shutil.copy(trial / name, source / name)
