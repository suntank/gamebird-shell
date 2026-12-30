#!/usr/bin/env python3
"""Build the three Game Bird initrds offline from trusted Pi OS firmware.

Requires zstd and the audited Game Bird layout (early newc + Zstandard newc).
Keep kernel modules, BusyBox hard links, ownership and special files intact.
"""

import argparse
import hashlib
from pathlib import Path
import re
import stat
import subprocess
import tempfile


PROJECT = Path(__file__).resolve().parents[1]
BINARY = "usr/local/lib/gamebird/gbsplash"
SPLASH = "scripts/init-top/00-gamebird-splash"
IMAGE = "usr/share/gamebird/boot/splash.rgb565"
IDENTITY = "scripts/init-bottom/gamebird-machine-id"
ORDER = "scripts/init-bottom/ORDER"
END = "TRAILER!!!"
PRIVATE = re.compile(
    r"(^|/)(machine-id|\.?random-seed|\.ssh|ssh_host_[^/]+|[a-z0-9_]+\.key|shadow|"
    r"gamebird-access|gamebird-identity|system-connections|wpa_supplicant\.conf|"
    r"parental_pin\.txt|setup-v1(?:\.tmp)?)(/|$)", re.I)


def require(ok, message):
    if not ok:
        raise ValueError(message)


def archive(data):
    """Read SVR4 newc records through the trailer, retaining original headers."""
    entries = {}
    offset = 0
    while True:
        header = data[offset:offset + 110]
        require(header.startswith(b"070701") and len(header) == 110, "Expected newc header")
        fields = [int(header[i:i + 8], 16) for i in range(6, 110, 8)]
        size, namesize = fields[6], fields[11]
        offset += 110
        name = data[offset:offset + namesize]
        require(name.endswith(b"\0") and b"\0" not in name[:-1], "Malformed newc filename")
        path = name[:-1].decode("utf-8")
        require(path not in entries and not path.startswith("/") and ".." not in path.split("/"),
                "Ambiguous archive path")
        offset = (offset + namesize + 3) & ~3
        body = data[offset:offset + size]
        require(len(body) == size, "Truncated archive")
        entries[path] = fields, body
        offset = (offset + size + 3) & ~3
        if path == END:
            return entries, data[offset:].lstrip(b"\0")


def encode(entries):
    result = bytearray()
    for path, (original, body) in entries.items():
        fields = original.copy()
        name = path.encode() + b"\0"
        fields[6], fields[11] = len(body), len(name)
        result.extend(("070701" + "".join(f"{n:08X}" for n in fields)).encode())
        result.extend(name)
        result.extend(bytes(-len(result) % 4))
        result.extend(body)
        result.extend(bytes(-len(result) % 4))
    result.extend(bytes(-len(result) % 512))
    return bytes(result)


def check_private(entries):
    for path, (_, body) in entries.items():
        require(not PRIVATE.search(path), f"Personal data path in initramfs: {path}")
        require(not re.search(rb"-----BEGIN [A-Z0-9 ]*PRIVATE KEY-----", body),
                f"Private key material in initramfs: {path}")


def unpack(raw):
    early, compressed = archive(raw)
    require(compressed.startswith(b"\x28\xb5\x2f\xfd"), "Expected Zstandard main archive")
    main, tail = archive(subprocess.check_output(["zstd", "-dq", "-c"], input=compressed))
    require(not tail, "Unexpected data after initramfs")
    return raw[:-len(compressed)], early, main


def prepare(raw, renderer, flavor):
    early_bytes, early, main = unpack(raw)
    check_private(early)
    # overlayroot can insert a build-time seed. It must not ship on clones.
    main.pop(".random-seed", None)
    check_private(main)
    paths = set(early) | set(main)
    kernels = {path.split("/")[3] for path in paths if path.startswith("usr/lib/modules/")}
    require(len(kernels) == 1, "Expected one kernel")
    kernel = kernels.pop()
    require(re.fullmatch(r"[0-9.+-]+rpt-rpi-" + flavor, kernel), "Kernel flavor mismatch")
    for driver in ("panel-mipi-dbi", "spi-bcm2835", "overlay"):
        require(any(f"/{driver}.ko" in path for path in paths), f"Missing driver {driver}")
    for path in ("usr/lib/firmware/panel.bin", "etc/gamebird/boot-splash.conf",
                 "usr/local/lib/gamebird/gbsplash-timeout", "scripts/init-bottom/overlayroot",
                 "usr/bin/findmnt", "usr/sbin/blkid", "usr/bin/mount", "usr/bin/umount"):
        require(path in paths, f"Missing dependency {path}")
    require(renderer.startswith(b"\x7fELF\x01\x01") and renderer[18:20] == b"\x28\x00"
            and int.from_bytes(renderer[36:40], "little") & 0x400,
            "Expected a 32-bit ARM hard-float renderer")
    require(main["scripts/init-top/ORDER"][1].startswith(f'/{SPLASH} "$@"\n'.encode()),
            "Unexpected splash boot order")
    order = main[ORDER][1]
    udev = b'/scripts/init-bottom/udev "$@"\n'
    overlay = b'/scripts/init-bottom/overlayroot "$@"\n'
    restore = f'/{IDENTITY} "$@"\n[ -e /conf/param.conf ] && . /conf/param.conf\n'.encode()
    require(order.count(udev) == order.count(overlay) == 1 and order.index(overlay) < order.index(udev),
            "Unexpected overlayroot boot order")
    order = order.replace(restore, b"")
    require(IDENTITY.encode() not in order, "Unknown machine ID hook ordering")
    additions = {
        BINARY: renderer,
        IMAGE: (PROJECT / "assets/boot/splash.rgb565").read_bytes(),
        SPLASH: (PROJECT / "packaging/initramfs/gamebird-splash-top").read_bytes(),
        IDENTITY: (PROJECT / "packaging/initramfs/gamebird-machine-id").read_bytes(),
        ORDER: order.replace(udev, restore + udev),
    }
    require(len(additions[IMAGE]) == 240 * 240 * 2, "Invalid splash dimensions")
    trailer = main.pop(END)
    if IDENTITY not in main:
        fields = main[SPLASH][0].copy()
        fields[0] = max(fields[0] for fields, _ in main.values()) + 1
        main[IDENTITY] = fields, b""
    for path, content in additions.items():
        fields = main[path][0]
        require(stat.S_ISREG(fields[1]) and fields[2:5] == [0, 0, 1],
                f"Unsafe owner, links or type at {path}")
        if path in (IDENTITY, SPLASH, BINARY):
            require(fields[1] & 0o111, f"Non-executable file at {path}")
        main[path] = fields, content
    main[END] = trailer
    check_private(main)
    result = early_bytes + subprocess.check_output(["zstd", "-q", "-3", "-c"], input=encode(main))
    _, _, verified = unpack(result)
    require(all(verified[path][1] == content for path, content in additions.items()),
            "Rebuilt payload verification failed")
    return kernel, result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("firmware", type=Path)
    parser.add_argument("renderer", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    require(args.output.resolve() != args.firmware.resolve(), "Use a separate staging directory")
    args.output.mkdir(parents=True, exist_ok=True)
    renderer = args.renderer.read_bytes()
    with tempfile.TemporaryDirectory(dir=args.output) as staging:
        for image, flavor in (("initramfs8", "v8"), ("initramfs7", "v7"), ("initramfs", "v6")):
            kernel, result = prepare((args.firmware / image).read_bytes(), renderer, flavor)
            for name in (image, f"initrd.img-{kernel}"):
                path = Path(staging) / name
                path.write_bytes(result)
                path.chmod(0o644)
            print(image, kernel, hashlib.sha256(result).hexdigest(), flush=True)
        for path in Path(staging).iterdir():
            path.replace(args.output / path.name)


if __name__ == "__main__":
    main()
