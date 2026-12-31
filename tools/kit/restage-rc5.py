#!/usr/bin/env python3
"""Apply the RC5 release to disposable RC4 factory volumes and verify bytes.

Only regular staging files with the factory geometry, UUID and receipts are
accepted. This does not support physical cards, mounts or previously used data.
"""
import argparse
import hashlib
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = "home/gamebird/gamebird-shell/"
GAMES = "data/nest/games/"
RECEIPT = "etc/gamebird/kit-build.sha256"
PROFILES = ["config/retroarch-psx.cfg", "config/retroarch-pcsx-rearmed-options.cfg"]
BASE = {
    "nest-files.sha256": "88dd66b83a1dc699c2c81f92d99857b7d54980a86f1692c92595756c9f4610b9",
    "kit-build.sha256": "b7f4d66444b514da95417b1e2426031503f59c36b3ae1957477b0734e03b54f7",
}
PAYLOAD = {
    GAMES+"drop-grid/main.py": "c9602abdfb2edcf9ea1fb494453d5e15f8b699eff90e8425a7ed4bf6fd698636",
    GAMES+"plastic-platoon-demo/quake2": "07ca7009d1724dd0f6f50dbec5b4ce46c8d7d7497dfeb251d29612d6720a2b71",
    GAMES+"plastic-platoon-demo/baseq2/gamebird.cfg": "927777085af6f2fa72ba6b660e64a0be6f336fa4d21fc7201df8aab43e41f67c",
    GAMES+"plastic-platoon-demo/README.txt": "66ee055ca571d8b318a97867b8e63510199b1551531cffb8c3c93201ced19eee",
}


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def receipt(path):
    result = {}
    for line in path.read_text().splitlines():
        digest, name = line.split("  ", 1)
        require(re.fullmatch(r"[a-zA-Z0-9 +._/-]+", name) and ".." not in name
                and not name.startswith("/") and name not in result, name)
        result[name] = digest
    return result


def check_volume(file, size, uuid):
    require(file.is_file() and not file.is_symlink() and file.stat().st_size == size
            and file.stat().st_nlink == 1, file)
    result = subprocess.check_output(["blkid", "-p", "-s", "UUID", "-o", "value", file], text=True)
    require(result.strip() == uuid, file)


def debug(volume, directory, commands, writable=False):
    result = subprocess.run(["debugfs", *(["-w"] if writable else []), "-f", "-", volume],
                            cwd=directory, text=True, input="\n".join(commands)+"\n",
                            capture_output=True, check=True)
    require(len(result.stderr.strip().splitlines()) == 1, result.stderr)
    return result.stdout


def verify(volume, checks):
    with tempfile.TemporaryDirectory(dir=volume.parent) as temp:
        debug(volume, temp, [f'dump "/{name}" {i}' for i, name in enumerate(checks)])
        for i, (name, digest) in enumerate(checks.items()):
            require(sha(Path(temp)/str(i)) == digest, name)
    print(volume.name, "read back", len(checks), "matching files")


def replace(volume, updates, uid, movie=False):
    cmds = []
    if movie:
        cmds.append("mkdir /"+ROOT+"assets/ui")
    with tempfile.TemporaryDirectory(dir=volume.parent) as temp:
        for i, (name, source) in enumerate(updates.items()):
            dest = Path(temp)/str(i)
            dest.write_bytes(source.read_bytes())
            mode = "0755" if name.endswith(("/gbshell", "/gblibd", "/gbhud", "/quake2")) else "0644"
            if not name.endswith(".gbv"):
                cmds.append(f'rm "/{name}"')
            cmds.extend([f'write {i} "/{name}"', f'set_inode_field "/{name}" mode 010{mode}',
                         f'set_inode_field "/{name}" uid {uid}', f'set_inode_field "/{name}" gid {uid}',
                         f'stat "/{name}"'])
            print("staging", name, mode, uid)
        result = debug(volume, temp, cmds, True)
        owners = re.findall(r"User:\s+(\d+)\s+Group:\s+(\d+)", result)
        require(owners == [(str(uid), str(uid))]*len(updates), "File ownership mismatch")
        modes = re.findall(r"Type: regular\s+Mode:\s+(\d+)", result)
        require(modes == ["0755" if name.endswith(("/gbshell", "/gblibd", "/gbhud", "/quake2"))
                          else "0644" for name in updates], "Unexpected modes")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("work", "rc4", "release", "platoon", "drop"):
        parser.add_argument(name, type=lambda p: Path(p).resolve(strict=True))
    args = parser.parse_args()
    root, data = args.work/"root.ext4", args.work/"data.ext4"
    check_volume(root, 10*1024**3, "a76206bf-fc14-4209-834e-7fc7275f6735")
    check_volume(data, 7323648*512, "c4cec087-bbc2-4864-9c06-52f4dd17c0a9")
    for name, digest in BASE.items():
        require(sha(args.rc4/name) == digest, "Incorrect baseline "+name)
    prev = receipt(args.rc4/"kit-build.sha256")
    stage = args.work/"staging/protected/root"
    protected = receipt(stage/RECEIPT)
    verify(root, {**prev, RECEIPT: BASE["kit-build.sha256"]})
    allowed = {ROOT+name for name in PROFILES+["build/"+n for n in
               ("gbshell", "gblibd", "gbhud", "shell-commit", "shell-payload.sha256")]}
    movie = ROOT+"assets/ui/tweetrix-v2.gbv"
    changed = {n: stage/n for n in protected if protected[n] != prev.get(n)}
    require(not prev.keys()-protected.keys() and changed.keys() <= allowed | {movie}, changed.keys())
    require(ROOT+"build/gbshell" in changed, "Shell was not updated")
    for name, digest in protected.items():
        require(sha(stage/name) == digest, name)
    changed[RECEIPT] = stage/RECEIPT
    nest = receipt(args.rc4/"nest-files.sha256")
    require(len(nest) == 264 and PAYLOAD.keys() <= nest.keys(), "Unexpected Game Bird library")
    before = {"gamebird-shell/"+n: v for n, v in nest.items()}
    before.update({"gamebird-shell/"+n: prev[ROOT+n] for n in PROFILES})
    before["gamebird-shell/data/volume"] = hashlib.sha256(b"35\n").hexdigest()
    verify(data, before)
    files = {}
    for name, digest in PAYLOAD.items():
        slug, rel = name.removeprefix(GAMES).split("/", 1)
        path = (args.drop if slug == "drop-grid" else args.platoon)/rel
        require(sha(path) == digest, str(path))
        files["gamebird-shell/"+name] = path
    for name in PROFILES:
        files["gamebird-shell/"+name] = stage/ROOT/name
    volume = args.work/"factory-volume"
    volume.write_text("90\n")
    files["gamebird-shell/data/volume"] = volume
    replace(data, files, 1000)
    replace(root, changed, 0, movie in changed)
    verify(data, {**before, **{n: sha(p) for n, p in files.items()}})
    verify(root, {**protected, RECEIPT: sha(stage/RECEIPT)})
    nest.update(PAYLOAD)
    (args.release/"nest-files.sha256").write_text("".join(f"{v}  {n}\n" for n,v in nest.items()))
    (args.release/"kit-build.sha256").write_bytes((stage/RECEIPT).read_bytes())
    for source, dest in [("shell-payload.sha256","shell-payload.sha256"),("shell-commit","source-commit.txt")]:
        (args.release/dest).write_bytes((stage/ROOT/"build"/source).read_bytes())


if __name__ == "__main__":
    main()
