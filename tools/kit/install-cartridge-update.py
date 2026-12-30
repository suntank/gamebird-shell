#!/usr/bin/env python3
"""Offline Linux RC1 to RC2 upgrade. Only write explicitly listed, verified files."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

SYSTEMS = ("gb", "gbc", "gba", "nes", "genesis")
KIT = "etc/gamebird/kit-build.sha256"
PAYLOAD = Path(__file__).resolve().parent
UUIDS = ("a76206bf-fc14-4209-834e-7fc7275f6735", "c4cec087-bbc2-4864-9c06-52f4dd17c0a9")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def validate_mounts(root, data):
    devices = []
    for path, uuid in zip((root, data), UUIDS):
        require(path != Path("/") and path.is_mount(), f"Expected a mounted SD partition at {path}")
        dev = path.stat().st_dev
        require(dev != Path("/").stat().st_dev, "Refusing to update the running system")
        device = Path(f"/dev/block/{os.major(dev)}:{os.minor(dev)}").resolve(strict=True)
        actual = subprocess.check_output(["/usr/sbin/blkid", "-p", "-s", "UUID", "-o", "value",
                                          str(device)], text=True).strip()
        require(uuid == actual, f"Unexpected filesystem on {device}")
        devices.append(Path("/sys/class/block", device.name).resolve(strict=True))
    require(devices[0].parent == devices[1].parent and devices[0] != devices[1],
            "The two partitions must be from the same card")


def checked(base, name):
    require(not name.startswith("/") and ".." not in Path(name).parts, f"Unsafe path {name}")
    target = base
    for component in Path(name).parts:
        target /= component
        require(not target.is_symlink(), f"Unexpected symbolic link at {target}")
        if target.exists():
            require(target.stat().st_dev == base.stat().st_dev, f"Nested mount at {target}")
    return target


def apply_update(root, data, write=False):
    manifest = json.loads((PAYLOAD / "manifest.json").read_text())
    require((checked(root, "etc/gamebird/kit")).is_file(), "Game Bird kit marker missing")
    pending = []
    directories = [checked(data, "gamebird-shell/roms/" + s) for s in SYSTEMS]
    for directory in directories:
        require(not directory.exists() or directory.is_dir(), f"Expected a directory at {directory}")
    for entry in manifest:
        volume, name, old, new, mode = entry
        require(volume in ("root", "data") and mode in (0o644, 0o755), "Unexpected manifest entry")
        base = root if volume == "root" else data
        src = checked(PAYLOAD / volume, name)
        dest = checked(base, name)
        require(src.is_file() and digest(src) == new, f"Damaged update file {src}")
        if dest.exists():
            require(dest.is_file(), f"Expected regular file at {dest}")
            current = digest(dest)
            if current == new:
                continue
            require(current == old, f"Changed or incompatible file at {dest}. Nothing written.")
        else:
            require(old is None, f"Missing RC1 file at {dest}. Nothing written.")
        pending.append((src, dest, new, mode, 1000 if base == data else 0))
    require(any(row[1] == KIT for row in manifest), "Missing release receipt")
    for base in (root, data):
        require(shutil.disk_usage(base).free > 32 * 1024**2, f"Need 32 MiB free on {base}")
    print(f"Preflight passed. {len(pending)} files to install.")
    if not write:
        return
    # Preflight rejects modified files. Each replacement is atomic and an
    # interruption can be retried with the same archive. Publish receipt last.
    def directory(path, uid):
        if not path.exists():
            path.mkdir(mode=0o755)
            os.chown(path, uid, uid)
            path.chmod(0o755)
    for folder in directories:
        directory(folder, 1000)
    for src, dest, expected, mode, owner in pending:
        directory(dest.parent, owner)
        with tempfile.NamedTemporaryFile(dir=dest.parent, delete=False) as stream:
            temp = Path(stream.name)
            try:
                stream.write(src.read_bytes())
                stream.flush()
                os.fchown(stream.fileno(), owner, owner)
                os.fchmod(stream.fileno(), mode)
                os.fsync(stream.fileno())
                require(digest(temp) == expected, f"Write check failed at {dest}")
                os.replace(temp, dest)
            finally:
                temp.unlink(missing_ok=True)
    os.sync()
    print("RC2 installed. Safely eject all card partitions before removing the card.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rootfs", type=Path)
    parser.add_argument("gamebird_data", type=Path)
    parser.add_argument("--apply", action="store_true", help="install after verification")
    args = parser.parse_args()
    try:
        require(os.geteuid() == 0, "Run with sudo on a Linux computer")
        volumes = (args.rootfs.resolve(strict=True), args.gamebird_data.resolve(strict=True))
        validate_mounts(*volumes)
        apply_update(*volumes, write=args.apply)
    except (ValueError, OSError, subprocess.CalledProcessError) as err:
        parser.error(str(err))
