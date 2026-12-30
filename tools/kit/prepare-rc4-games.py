#!/usr/bin/env python3
"""Stage RC4's offline game fixes from the publisher's local release archives."""
import argparse
import hashlib
from pathlib import Path
import shutil
from zipfile import ZipFile


# Keep the download records for the published releases. The separate kit
# receipt covers the actual files installed on the factory card.
RC3_RECEIPT = "8f006e480998a83a27105f000fa7f8adbc26456e30681703002fc9152f37d9a9"
DROP_GRID = "7c1e2229b930d2a3769bc61f0ea1a2e8c638b157531b33d91a05d72b80c25b24"
HATCHLING = "726017f95813f965358f8d19bf44094c371571509ddea8cc24dfe4434846121d"
PLATOON = "489389f432cf37ae7c01430f4be40c75b606d93d1d84ea963116808db5e9b071"


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def receipt(image):
    return "".join(f"{digest(image / name)}  {name}\n" for name in sorted(
        str(path.relative_to(image)) for path in image.rglob("*") if path.is_file()))


def replace(path, old, new):
    text = path.read_text()
    if text.count(old) != 1:
        raise ValueError(f"Unexpected template in {path.name}")
    path.write_text(text.replace(old, new))


def prepare(args):
    for path, expected in ((args.receipt, RC3_RECEIPT), (args.drop_grid, DROP_GRID),
                           (args.hatchling, HATCHLING), (args.platoon, PLATOON)):
        if digest(path) != expected:
            raise ValueError(f"Unexpected input: {path.name}")

    # Only copy the verified factory files, never saves or data from a test run.
    image = args.output / "image"
    args.output.mkdir()
    for line in args.receipt.read_text().splitlines():
        expected, name = line.split("  ", 1)
        source = args.source / name
        if source.is_symlink() or digest(source) != expected:
            raise ValueError(f"Incorrect factory file: {name}")
        target = image / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(source, target)

    games = image / "data/nest/games"
    for slug, archive in (("drop-grid", args.drop_grid), ("hungry-hatchling", args.hatchling)):
        # The updated builds support button-only D-pads. Hatchling also ships
        # audio-only Vorbis files and configures its mixer before pygame.init.
        folder = games / slug
        files = {str(p.relative_to(folder)) for p in folder.rglob("*") if p.is_file()}
        with ZipFile(archive) as package:
            if files != set(package.namelist()):
                raise ValueError(f"{slug} requires a new Nest registration")
            for name in files:
                (folder / name).write_bytes(package.read(name))

    # The engine reserves 2048 frames per decoder read in an 8192-frame
    # ring. A 4096-short block of 24 kHz mono can expand to 8192 frames.
    # Restore 48 kHz stereo (2048 frames per read) and match the SDL mixer.
    demo = games / "plastic-platoon-demo"
    with ZipFile(args.platoon) as package:
        for track in (demo / "baseq2/music").glob("*.ogg"):
            track.write_bytes(package.read(str(track.relative_to(demo))))
        # Nest repairs its launcher icon from the installed package on startup.
        portrait = package.read("icon.png")
        (demo / "icon.png").write_bytes(portrait)
        (image / "apps/nest-plastic-platoon-demo.png").write_bytes(portrait)
    replace(demo / "launch.sh", "+set s_sdldriver alsa", "+set s_sdldriver alsa +set s_khz 48")
    for name in ("README.txt", "make-handheld.py"):
        replace(demo / name, "24 kHz mono Vorbis music", "48 kHz stereo Vorbis music")
        replace(demo / name, "64 px icon", "soldier portrait")
    replace(demo / "make-handheld.py", "branding/plastic-platoon.png", "branding/plastic-platoon-gnome.png")
    replace(demo / "handheld-assets.sh",
            'ffmpeg -loglevel error -nostdin -i "$music_source/${path#music/}" -threads 1 '
            '-ac 1 -ar 24000 -c:a libvorbis -q:a 2 -map_metadata -1 "$dst"',
            'cp "$music_source/${path#music/}" "$dst"')
    (args.output / "image.sha256").write_text(receipt(image))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="RC3 staging tree containing apps and data/nest")
    parser.add_argument("receipt", type=Path, help="RC3 nest-files.sha256")
    parser.add_argument("output", type=Path, help="fresh staging directory for RC4")
    parser.add_argument("--drop-grid", type=Path, required=True)
    parser.add_argument("--hatchling", type=Path, required=True)
    parser.add_argument("--platoon", type=Path, required=True, help="full Game Bird demo ZIP")
    prepare(parser.parse_args())
