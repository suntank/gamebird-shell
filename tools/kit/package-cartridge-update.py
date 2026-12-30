"""Build the offline RC1 to RC2 file delta from trusted release receipts."""
import argparse
from pathlib import Path
from hashlib import sha256
import json
import shutil


def hashes(path):
    return {line[66:].removeprefix("./"): line[:64] for line in path.read_text().splitlines()}


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def build(source, previous, out):
    out.mkdir()
    manifest = []
    def emit(volume, name, old):
        item = source / ("protected/root" if volume == "root" else "writable") / name
        dest = out / volume / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(item, dest)
        manifest.append([volume, name, old, digest(item), item.stat().st_mode & 0o755])

    before = hashes(previous / "emulator-files.sha256")
    for path in sorted((source / "writable").rglob("*")):
        if not path.is_file():
            continue
        name = str(path.relative_to(source / "writable"))
        if name.startswith(("gamebird-shell/licenses/", "gamebird-shell/third-party-source/",
                            "retroarch/config/cores/")) and before.get(name) != digest(path):
            emit("data", name, before.get(name))
    receipt = "etc/gamebird/kit-build.sha256"
    before = hashes(previous / "kit-build.sha256")
    after = hashes(source / "protected/root" / receipt)
    for name, value in after.items():
        if before.get(name) == value:
            continue
        if not name.startswith("home/gamebird/gamebird-shell/"):
            raise ValueError(f"Unexpected system change {name}")
        if "/config/" in name:
            if name in before:
                raise ValueError("Existing config change requires migration")
            emit("data", name.removeprefix("home/gamebird/"), None)
        emit("root", name, before.get(name))
    emit("root", receipt, digest(previous / "kit-build.sha256"))
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    shutil.copyfile(Path(__file__).with_name("install-cartridge-update.py"), out / "install.py")
    print(f"Packaged {len(manifest)} files")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("staging", "rc1", "destination"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    build(args.staging, args.rc1, args.destination)
