#!/usr/bin/env python3
"""Stage missing kit components before installing any profiles that use them."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile

SOURCE = Path(__file__).resolve().parents[1]
# First digest is the target. Other digests identify replaceable factory files.
COMPONENTS = json.loads((SOURCE / "scripts/kit-components.json").read_text())
REVISION = "cb6c4266b24240e46f5f7388a73d0cc4a24637ae"
ARCHIVE_SHA = "e526bdc6662d525a22ff7584589cdcea73fd886395a557730deb8ee2d0a80721"
MOVIE = "home/gamebird/gamebird-shell/assets/ui/tweetrix-v2.gbv"
SYSTEMS = ("gb", "gbc", "gba", "nes", "genesis")
OLD_PROFILES = {
    "retroarch-pcsx-rearmed-options.cfg": {"34527550ee822dbf698c9d17592de9918c8f8b2fbe3dc79cd4227065094306f2"},
    "retroarch-psx.cfg": {"c98324e4f24b89a3f11a7cfeed1ab2e9666ce600d9e35b0d512ce2235091e867"},
    "retroarch-snes.cfg": {"a69ee323f4de8d1af3a90168c8279fd83bbe2832a36d89f48b553d0e44a91415"},
    "systems.d/snes.json": {"78928aeb64b43d692e5c6e234316b3a641549576e332a435e531f3f5cd6e0d6c",
                             "4a4061e37fac9065ef27c3bf4954f8b83ccb2f0e2ffd2f076deb83b9049fcfb0"},
}


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def checked(root, name, directory=False):
    path = root / name
    if not path.is_relative_to(root) or path.resolve() != path or path.is_symlink():
        raise ValueError(f"Unexpected path or link: {name}")
    if path.exists() and not (path.is_dir() if directory else path.is_file()):
        raise ValueError(f"Unexpected file type: {name}")
    return path


def required(root):
    if checked(root, "etc/gamebird/kit").read_text().strip() != "kit_profile_version=1":
        raise ValueError("Unsupported Game Bird kit")
    for name in SYSTEMS:
        checked(root, "data/gamebird-shell/roms/" + name, directory=True)
    missing = {}
    for name, hashes in COMPONENTS.items():
        dest = checked(root, name)
        old = digest(dest) if dest.exists() else None
        if old == hashes[0]:
            continue
        if old is not None and old not in hashes[1:]:
            raise ValueError(f"Modified component, left untouched: {name}")
        missing[name] = old
    return missing


def fetch(work, name, expected, limit):
    out = work / name
    if not out.exists():
        url = f"https://raw.githubusercontent.com/suntank/gamebird-shell/{REVISION}/{name}"
        subprocess.run(["curl", "-fsSL", "--proto", "=https", "--connect-timeout", "15",
                        "--retry", "2", "--max-time", "900", "--max-filesize", str(limit),
                        "-o", out, url], check=True)
    if out.is_symlink() or out.stat().st_size > limit or digest(out) != expected:
        raise ValueError(f"Bad download: {name}")
    return out


def prepare(root, work):
    wanted = required(root)
    mib = 1024 * 1024
    # Reserve space for the native build, dependencies and same-disk staging.
    for path, amount in ((work, 160 + (72 if MOVIE in wanted else 0)),
                         (root, 48 + (72 if MOVIE in wanted else 0))):
        if shutil.disk_usage(path).free < amount * mib:
            raise ValueError(f"Need {amount} MiB free on {path}")
    if MOVIE in wanted:
        fetch(work, "tweetrix-v2.gbv", COMPONENTS[MOVIE][0], 72 * mib)
    if wanted.keys() - {MOVIE}:
        bundle = fetch(work, "components.tar.xz", ARCHIVE_SHA, 12 * mib)
        remaining = set(COMPONENTS) - {MOVIE}
        with tarfile.open(bundle, "r:xz") as tar:
            for entry in tar:
                if entry.name not in remaining or not entry.isfile() or entry.size > 8 * mib:
                    raise ValueError(f"Unexpected component: {entry.name}")
                remaining.remove(entry.name)
                # Never extract archive paths or apply metadata supplied by tar.
                path = work / COMPONENTS[entry.name][0]
                with tar.extractfile(entry) as src, path.open("wb") as dst:
                    shutil.copyfileobj(src, dst)
                if digest(path) != path.name:
                    raise ValueError(f"Bad component: {entry.name}")
        if remaining:
            raise ValueError("Incomplete kit download")
    print(f"Verified kit preflight, {len(wanted)} components needed")


def profiles(root, source):
    # Do not rsync the config tree over a populated card. Keep all personal
    # settings and modified profiles. Seed the RC2 and RC7 additions only.
    names = list(OLD_PROFILES) + ["retroarch-snes-options.cfg",
        "retroarch-mgba-options.cfg", "retroarch-clownmdemu-options.cfg",
        "retroarch-quicknes-options.cfg"]
    names += [f"systems.d/{system}.json" for system in SYSTEMS]
    names += [f"retroarch-{system}.cfg" for system in SYSTEMS if system != "gbc"]
    for name in names:
        target = "data/gamebird-shell/config/" + name
        dest = checked(root, target)
        src = checked(source, "config/" + name)
        old = digest(dest) if dest.exists() else None
        new = digest(src)
        if old is None or (old != new and old in OLD_PROFILES.get(name, ())):
            yield target, src, old, new


def make_directories(root, path):
    if path == root or path.is_dir():
        return
    make_directories(root, path.parent)
    path.mkdir(mode=0o755)
    if os.geteuid() == 0 and path.is_relative_to(root / "data"):
        os.chown(path, 1000, 1000)


def replace(src, dest, mode, owner, expected):
    with tempfile.NamedTemporaryFile(dir=dest.parent, delete=False) as tmp:
        temp = Path(tmp.name)
        try:
            with src.open("rb") as inp:
                shutil.copyfileobj(inp, tmp)
            tmp.flush()
            if os.geteuid() == 0:
                os.fchown(tmp.fileno(), *owner)
            os.fchmod(tmp.fileno(), mode)
            os.fsync(tmp.fileno())
            if digest(temp) != expected:
                raise ValueError(f"Verification failed: {dest}")
            os.replace(temp, dest)
        finally:
            temp.unlink(missing_ok=True)


def install(root, work, source=SOURCE):
    plan = []
    for name, old in required(root).items():
        new = COMPONENTS[name][0]
        src = work / ("tweetrix-v2.gbv" if name == MOVIE else new)
        if src.is_symlink() or digest(src) != new:
            raise ValueError(f"Staged component changed: {name}")
        plan.append((name, src, old, new))
    plan.extend(profiles(root, source))
    # Back up only replaced factory files. A retry after power loss recognizes
    # each complete old or new file and supplies missing dependencies first.
    with tempfile.TemporaryDirectory(dir=work) as tmp:
        undo = []
        try:
            for name, src, old, new in plan:
                dest = checked(root, name)
                make_directories(root, dest.parent)
                if old is None:
                    if dest.exists():
                        raise ValueError(f"Destination changed: {name}")
                    original = None
                else:
                    st = dest.stat()
                    backup = Path(tmp) / str(len(undo))
                    shutil.copyfile(dest, backup)
                    if digest(backup) != old:
                        raise ValueError(f"Destination changed: {name}")
                    original = (backup, dest, st.st_mode & 0o777, (st.st_uid, st.st_gid), old)
                owner = (1000, 1000) if name.startswith("data/") else (0, 0)
                mode = 0o755 if name.endswith(".so") and not name.startswith("usr/lib/") else 0o644
                replace(src, dest, mode, owner, new)
                undo.append((dest, original))
            for system in SYSTEMS:
                make_directories(root, checked(root, "data/gamebird-shell/roms/" + system, True))
            if required(root):
                raise ValueError("Incomplete kit installation")
        except BaseException:
            for dest, original in reversed(undo):
                if original:
                    replace(*original)
                else:
                    dest.unlink()
            raise
    print(f"Verified {len(COMPONENTS)} factory components and installed {len(plan)} files")


if __name__ == "__main__":
    try:
        {"prepare": prepare, "install": install}[sys.argv[1]](Path("/"), Path(sys.argv[2]))
    except (ValueError, OSError, tarfile.TarError, subprocess.CalledProcessError) as exc:
        sys.exit(f"Kit upgrade failed: {exc}")
