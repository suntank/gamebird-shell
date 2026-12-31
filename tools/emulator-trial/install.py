#!/usr/bin/env python3
"""Local, unprivileged, offline spare-card install or archival rollback."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import tempfile

KIT = Path(__file__).resolve().parent
TRIAL = Path("data/emulator-trial")
APPS = [Path(f"apps/{name}.sh") for name in ("Test A RC6", "Test B Emulators", "Test C Alternate")]
FINGERPRINTS = {
    "gamebird-shell/config/systems.d/apps.json":
    "73c2f637bf16d1a4a9396897c4fb4f81f67047c6c7635a1d62aab621a74dfdbd",
    "retroarch/config/cores/pcsx_rearmed_libretro.so":
    "54000ce46dc260cfa05a665829cad123e79a0a21c18dd946b91e6d87fc891c99",
    "retroarch/config/cores/mupen64plus_libretro.so":
    "913668c19115dc9467fe28a79983610688718ae79b9b04daeec061365ef59ca1",
    "retroarch/config/cores/mupen64plus_gbfast_libretro.so":
        "a4b9130f320858b3ad05dfb96ba1ac5c6f16d716a2e4a6fb4bda68eb38fd8c1f",
    "retroarch/config/cores/gamebird_n64_spi.so":
        "7fd2ee376e4478aa5b390f658072764d5b71a9564bb1062fa79ed76151a7b0da",
}


def digest(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def check(safe, message):
    if not safe:
        raise SystemExit(message)


def verify(payload):
    files = json.loads((KIT / "payload.json").read_text())
    paths = list(payload.rglob("*"))
    check(all(not p.is_symlink() and (p.is_dir() or p.is_file()) for p in paths),
          "Unexpected link or special file")
    check({str(p.relative_to(payload)): digest(p) for p in paths if p.is_file()} == files,
          "Unexpected payload contents")
    for path in [*APPS, *(TRIAL / x for x in ("baseline", "candidate", "gblaunch", "display", "run-core"))]:
        check((payload / path).stat().st_mode & 0o100, "Extract the archive on Linux preserving executable permissions")


def update(mount, action):
    root = mount / "gamebird-shell"
    for folder in [root, root / "apps", root / "data"]:
        check(folder.resolve() == folder and folder.is_dir() and folder.stat().st_dev == mount.stat().st_dev
              and folder.stat().st_uid == os.getuid() == 1000,
              "Expected an offline RC6 data volume owned by user 1000")
    files = [TRIAL, *APPS]
    payload = KIT / "payload"
    verify(payload)
    if action == "install":
        for name, expected in FINGERPRINTS.items():
            file = mount / name
            check(file.resolve() == file and file.is_file() and digest(file) == expected,
                  "Stock RC6 software checks failed")
        check(not any(os.path.lexists(root / f) for f in files), "A trial path already exists")
        check(shutil.disk_usage(mount).free >= 128 * 1024**2, "Leave at least 128 MiB free")
        with tempfile.TemporaryDirectory(dir=root, prefix=".staging-") as tmp:
            stage = Path(tmp) / "payload"
            shutil.copytree(payload, stage)
            verify(stage)
            moved = []
            try:
                for name in files:
                    (stage / name).rename(root / name)
                    moved.append(name)
            except BaseException:
                for name in reversed(moved):
                    (root / name).rename(stage / name)
                raise
        print("Installed three test apps and private emulator-trial directory. Eject safely.")
    else:
        trial = root / TRIAL
        check(trial.is_dir() and not trial.is_symlink() and
              (trial / "requires.json").is_file() and not (trial / "requires.json").is_symlink() and
              digest(trial / "requires.json") == digest(payload / TRIAL / "requires.json"),
              "No matching trial directory")
        for app in APPS:
            file = root / app
            check(file.is_file() and not file.is_symlink() and digest(file) == digest(payload / app),
                  "Test app changed or missing. Nothing moved.")
        backup = Path(tempfile.mkdtemp(dir=root, prefix=".retired-emulator-trial-"))
        moved = []
        try:
            for name in [*APPS, TRIAL]:
                (root / name).rename(backup / name.name)
                moved.append(name)
        except BaseException:
            for name in reversed(moved):
                (backup / name.name).rename(root / name)
            raise
        print(f"Retired the test apps. Private results and scratch saves preserved in {backup}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["install", "rollback"])
    parser.add_argument("spare_data_mount", type=Path)
    args = parser.parse_args()
    target = args.spare_data_mount.resolve(strict=True)
    check(target.is_mount() and target not in (Path("/"), Path("/data"), Path.home()),
          "Choose the mounted GAMEBIRD-DATA volume of a spare card on a Linux PC")
    update(target, args.action)
