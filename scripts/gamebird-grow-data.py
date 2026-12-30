#!/usr/bin/python3 -I
"""First boot of the 14 GiB Game Bird SD image, after systemd mounts /data."""

import json
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import tempfile


DISK = "/dev/mmcblk0"
PART = DISK + "p3"
BLOCK = Path("/sys/class/block/mmcblk0")
DATA = Path("/data")
MACHINE_ID = Path("/etc/machine-id")
NO_GROW = Path("/etc/gamebird/no-grow-data")
MODEL = Path("/proc/device-tree/model")
UUID = "c4cec087-bbc2-4864-9c06-52f4dd17c0a9"
START = 22036480
INITIAL = 7323648
# growpart reserves a small tail even with a DOS partition table.
MARGIN = 4096  # sectors, 2 MiB


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def run(*args):
    return subprocess.run(args, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                          env={"PATH": "/usr/sbin:/usr/bin:/sbin:/bin", "LC_ALL": "C"},
                          text=True, check=True).stdout


def save_once(path, value):
    # Link the complete file into place without replacing an existing ID.
    with tempfile.NamedTemporaryFile(dir=path.parent) as temp:
        temp.write(value)
        temp.flush()
        os.fsync(temp.fileno())
        os.link(temp.name, path)
    directory = os.open(path.parent, os.O_DIRECTORY)
    try:
        os.fsync(directory)
    finally:
        os.close(directory)


def persist_identity(system):
    current = MACHINE_ID.read_bytes()
    require(re.fullmatch(rb"[a-f0-9]{32}\n", current) and current != b"0" * 32 + b"\n",
            "systemd did not generate a machine ID")
    saved = system / "machine-id"
    require(not saved.is_symlink(), "Unsafe machine ID path")
    if saved.exists():
        info = saved.stat()
        require(stat.S_ISREG(info.st_mode) and info.st_uid == os.geteuid()
                and stat.S_IMODE(info.st_mode) == 0o600 and info.st_size == 33
                and saved.read_bytes() == current, "Machine ID restore failed, retaining original")
    else:
        save_once(saved, current)


def check_device(mountpoint, partition):
    device = Path(partition).stat()
    require(stat.S_ISBLK(device.st_mode) and mountpoint.is_mount()
            and mountpoint.stat().st_dev == device.st_rdev, f"Unexpected mount at {mountpoint}")


def check_data():
    check_device(DATA, PART)
    fields = dict(line.split("=", 1) for line in
                  run("/usr/sbin/blkid", "-p", "-o", "export", PART).splitlines() if "=" in line)
    require(fields.get("TYPE") == "ext4" and fields.get("UUID") == UUID
            and fields.get("LABEL") == "GAMEBIRD-DATA", "Unexpected data filesystem")
    for directory in (DATA, DATA / "system"):
        info = directory.lstat()
        require(stat.S_ISDIR(info.st_mode) and info.st_uid == os.geteuid()
                and not info.st_mode & 0o022, f"Unsafe directory {directory}")


def geometry():
    # Only the final partition's length may differ, for a card already
    # expanded before an interruption. Match disk and kernel views.
    table = json.loads(run("/usr/sbin/sfdisk", "--json", DISK))["partitiontable"]
    parts = table["partitions"]
    require(table["label"] == "dos" and table["unit"] == "sectors"
            and table["sectorsize"] == 512 and len(parts) == 3, "Unexpected partition table")
    size = parts[2]["size"]
    expected = [(16384, 1048576, "c"), (1064960, 20971520, "83"), (START, size, "83")]
    for n, (start, length, kind) in enumerate(expected, 1):
        part = parts[n - 1]
        kernel = BLOCK / f"mmcblk0p{n}"
        require(part["node"] == DISK + f"p{n}" and part["type"] == kind
                and part["start"] == start == int((kernel / "start").read_text())
                and part["size"] == length == int((kernel / "size").read_text()),
                f"Unexpected partition {n} or stale kernel table")
    total = int((BLOCK / "size").read_text())
    free = total - START - size
    require(START + INITIAL <= total <= 2**32 and free >= 0 and size >= INITIAL
            and (size == INITIAL or free < MARGIN), "Unexpected card capacity or data layout")
    return size, free


def filesystem_sectors():
    details = run("/usr/sbin/tune2fs", "-l", PART)
    fields = dict(line.split(":", 1) for line in details.splitlines() if ":" in line)
    block_bytes = int(fields["Block size"])
    require(block_bytes in (1024, 2048, 4096), "Unexpected ext4 block size")
    return int(fields["Block count"]) * (block_bytes // 512)


def expand():
    require(MODEL.read_bytes().startswith(b"Raspberry Pi")
            and (BLOCK / "device/type").read_text().strip() == "SD"
            and (BLOCK / "ro").read_text().strip() == "0", "Expected a writable Raspberry Pi SD card")
    check_device(Path("/media/root-ro"), DISK + "p2")
    size, free = geometry()
    used = filesystem_sectors()
    require(0 < used <= size, "Unexpected ext4 size")
    if free >= MARGIN:
        # The packaged cloud-utils helper backs up the table, preserves
        # partition starts and uses partx to refresh the running kernel.
        run("/usr/bin/growpart", "--update", "on", DISK, "3")
        check_data()
        size, free = geometry()
        require(size > INITIAL and free < MARGIN, "Partition expansion incomplete")
    if size - used >= MARGIN:
        # The filesystem may still need growing after an interrupted boot.
        # No explicit target size, formatting, unmount or forced fsck.
        run("/usr/sbin/resize2fs", PART)
        require(0 <= size - filesystem_sectors() < MARGIN, "Filesystem expansion incomplete")


def main():
    check_data()
    system = DATA / "system"
    persist_identity(system)
    done = system / "gamebird-data-grown"
    if not NO_GROW.exists() and not done.exists():
        expand()
        save_once(done, b"1\n")


if __name__ == "__main__":
    try:
        require(os.geteuid() == 0 and len(sys.argv) == 1, "Requires root without arguments")
        main()
    except (OSError, ValueError, KeyError, TypeError, RuntimeError, subprocess.SubprocessError) as error:
        sys.exit(f"Game Bird first boot: {error}")
