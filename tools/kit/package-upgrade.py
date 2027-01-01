#!/usr/bin/env python3
"""Rebuild the RC8 updater downloads from a verified, unmounted factory image."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile

IMAGE = "f5514a4acda6b7dd98aa4428eefcb52e472477782a0e20b79ae441fce71ced5c"
SHELL = "home/gamebird/gamebird-shell"
MOVIE = SHELL + "/assets/ui/tweetrix-v2.gbv"
ROOT = Path(__file__).resolve().parents[2]


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def build(image, out):
    if not image.is_file() or digest(image) != IMAGE:
        raise ValueError("Expected the verified RC8 factory image")
    manifest = json.loads((ROOT / "scripts/kit-components.json").read_text())
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as folder:
        stage = Path(folder)
        for data, sector in ((False, 1064960), (True, 22036480)):
            commands = []
            for name in manifest:
                if data == name.startswith("data/"):
                    src = name.removeprefix("data/") if data else name
                    dest = stage / name
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    commands.append(f'dump "/{src}" "{dest}"')
            subprocess.run(["debugfs", "-f", "-", f"{image}?offset={sector * 512}"],
                           input="\n".join(commands)+"\n", text=True, check=True,
                           stdout=subprocess.DEVNULL)
        with tarfile.open(out / "components.tar.xz", "w:xz", preset=6) as archive:
            for name, entry in sorted(manifest.items()):
                path = stage / name
                if digest(path) != entry[0]:
                    raise ValueError(f"Factory digest mismatch for {name}")
                if name == MOVIE:
                    shutil.copyfile(path, out / path.name)
                    continue
                info = tarfile.TarInfo(name)
                info.size = path.stat().st_size
                with path.open("rb") as f:
                    archive.addfile(info, f)
    for name in ("components.tar.xz", "tweetrix-v2.gbv"):
        print(digest(out / name), name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    build(args.image, args.out)
