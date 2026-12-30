#!/usr/bin/env python3
"""Assemble a new 14 GiB disk, retaining only the three prepared volumes."""
import argparse
import hashlib
import os
from pathlib import Path
import struct
import subprocess


MIB = 1024 * 1024
SIZE = 14 * 1024 * MIB
PARTS = (("boot.fat", 16384, 1048576, 0x0c),
         ("root.ext4", 1064960, 20971520, 0x83),
         ("data.ext4", 22036480, 7323648, 0x83))


def chs(lba):
    cylinder, offset = divmod(lba, 255 * 63)
    if cylinder > 1023:
        return bytes.fromhex("feffff")
    head, sector = divmod(offset, 63)
    return bytes([head, sector + 1 | ((cylinder >> 2) & 0xc0), cylinder & 255])


def mbr():
    sector = bytearray(512)
    struct.pack_into("<I", sector, 440, 0x93a62def)
    for n, (_, start, count, code) in enumerate(PARTS):
        struct.pack_into("<B3sB3sII", sector, 446 + n * 16, 0, chs(start), code,
                         chs(start + count - 1), start, count)
    sector[510:] = b"\x55\xaa"
    return sector


def check_volumes(work):
    for name, _, count, _ in PARTS:
        path = work / name
        if not path.is_file() or path.is_symlink() or path.stat().st_size != count * 512:
            raise ValueError(f"Wrong volume size or type for {path}")
        subprocess.run(["fsck.fat" if name.endswith(".fat") else "e2fsck", "-n", path], check=True)
    for name, label, uuid in (
        ("root.ext4", "rootfs", "a76206bf-fc14-4209-834e-7fc7275f6735"),
        ("data.ext4", "GAMEBIRD-DATA", "c4cec087-bbc2-4864-9c06-52f4dd17c0a9"),
    ):
        info = subprocess.check_output(["blkid", "-p", "-o", "export", work / name], text=True)
        if f"LABEL={label}\n" not in info or f"UUID={uuid}\n" not in info:
            raise ValueError(f"Unexpected volume identity for {name}")


def assemble(work, out):
    check_volumes(work)
    if out.suffix != ".img":
        raise ValueError("Use a new .img file")
    # Build a new sparse image from allocated ext4 blocks only. Previously
    # freed blocks, unused space in the temporary volume, and all other
    # partitions of any reference image must never enter the output stream.
    for fs_name, path in [("root.ext4", "/var/swap"), ("root.ext4", "/swapfile"),
                          ("data.ext4", "/system/swap/swapfile")]:
        result = subprocess.run(["debugfs", "-R", "stat " + path, work / fs_name],
                                capture_output=True, text=True, check=True, env=dict(os.environ, LC_ALL="C"))
        if "File not found" not in result.stderr:
            raise ValueError("Verify absence of " + path)
    with out.open("xb"):
        pass
    root_start = PARTS[1][1] * 512
    subprocess.run(["e2image", "-ra", "-O", str(root_start), work / "root.ext4", out], check=True)
    if out.stat().st_size != PARTS[2][1] * 512:
        raise ValueError("Root filesystem does not end at the start of /data")
    zero = bytes(MIB)
    with out.open("r+b") as disk:
        disk.write(mbr())
        for name, start, count, _ in (PARTS[0], PARTS[2]):
            disk.seek(start * 512)
            with (work / name).open("rb") as part:
                for block in iter(lambda: part.read(MIB), b""):
                    if block == zero:
                        disk.seek(MIB, 1)
                    else:
                        disk.write(block)
            if disk.tell() != (start + count) * 512:
                raise ValueError("Incomplete partition")
        if disk.tell() != SIZE:
            raise ValueError("Incorrect raw size")
        disk.truncate()
        disk.flush()
        os.fsync(disk.fileno())
    subprocess.run(["sfdisk", "--verify", out], check=True)
    digest = hashlib.sha256()
    with out.open("rb") as raw:
        for block in iter(lambda: raw.read(4 * MIB), b""):
            digest.update(block)
    out.with_suffix(".img.sha256").write_text(f"{digest.hexdigest()}  {out.name}\n")
    print(digest.hexdigest(), out.name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("work", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    assemble(args.work, args.out)
