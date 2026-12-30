#!/usr/bin/python3 -I
"""Install Game Bird setup and opt-in access on a protected root or mounted kit."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

SOURCE = Path(__file__).resolve().parents[1]
SHELL = Path("home/gamebird/gamebird-shell")
UNITS = ("gamebird-identity.service", "gamebird-samba.service", "gamebird-ssh.service")
FILES = {
    "scripts/gamebird-identity.py": ("usr/local/lib/gamebird/gamebird-identity", 0o755),
    "scripts/gamebird-access.py": ("usr/local/lib/gamebird/gamebird-access", 0o755),
    "packaging/sudoers/gamebird-identity": ("etc/sudoers.d/gamebird-identity", 0o440),
    "packaging/sudoers/gamebird-access": ("etc/sudoers.d/gamebird-access", 0o440),
    "packaging/samba/smb.conf": ("etc/gamebird/smb.conf", 0o644),
    "packaging/ssh/sshd_config": ("etc/gamebird/sshd_config", 0o644),
    **{f"packaging/systemd/{unit}": (f"etc/systemd/system/{unit}", 0o644) for unit in UNITS},
}


def target(root, relative):
    path = root / relative
    if not path.is_relative_to(root) or path.resolve() != path:
        raise ValueError(f"Unexpected symlink or path on target: {relative}")
    return path


def write(path, content, mode):
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as handle:
        temporary = Path(handle.name)
        try:
            os.fchmod(handle.fileno(), mode)
            handle.write(content)
            handle.flush()
            os.fsync(handle.fileno())
            temporary.replace(path)
        finally:
            temporary.unlink(missing_ok=True)
    if path.read_bytes() != content or (path.stat().st_mode & 0o777) != mode:
        raise OSError(f"Couldn't verify {path}")


def digest(data):
    return hashlib.sha256(data).hexdigest()


def offline_payload(root, binary):
    # The optional binary install is for an existing, trusted, powered-off kit.
    # Only the shell and its receipts change. Never mount or seed owner data.
    if root == Path("/") or not target(root, "etc/gamebird/kit").is_file():
        raise ValueError("Expected an offline Game Bird kit root partition")
    build = SHELL / "build"
    commit = target(root, build / "shell-commit").read_text().strip()
    contents = binary.read_bytes()
    if (not re.fullmatch("[0-9a-f]{40}", commit) or commit.encode() not in contents or
            contents[:6] != b"\x7fELF\x01\x01" or contents[18:20] != b"\x28\x00"):
        raise ValueError("Expected a 32-bit ARM shell built from the installed base revision")
    current = target(root, build / "gbshell").read_bytes()
    old_hash, new_hash = digest(current), digest(contents)
    receipt = build / "shell-payload.sha256"
    text = target(root, receipt).read_text()
    match = re.search(r"^([0-9a-f]{64})  gbshell$", text, re.M)
    if not match or (match[1] != old_hash and old_hash != new_hash):
        raise ValueError("Shell doesn't match its installed receipt")
    for path in ("usr/sbin/sshd", "usr/sbin/smbd", "usr/bin/smbpasswd", "usr/bin/openssl",
                 "usr/bin/ssh-keygen", "usr/bin/hostnamectl", "usr/bin/timedatectl",
                 "usr/share/zoneinfo/zone.tab"):
        if not target(root, path).is_file():
            raise ValueError(f"Missing kit dependency: {path}")
    for unit in ("ssh.service", "ssh.socket", "smbd.service", "nmbd.service", "samba-ad-dc.service"):
        if any((root / "etc/systemd/system").glob(f"*.wants/{unit}")):
            raise ValueError(f"Disable the existing {unit} before installing on a kit")
    return {
        Path("usr/local/lib/gamebird/gamebird-updater"):
            ((SOURCE / "scripts/gamebird-updater.sh").read_bytes(), 0o755),
        build / "gbshell": (contents, 0o755),
        receipt: (text.replace(match[0], f"{new_hash}  gbshell").encode(), 0o644),
    }


def install(root, binary=None):
    root = root.resolve(strict=True)
    if not target(root, SHELL).is_dir():
        raise ValueError("Missing Game Bird system directory")
    extras = offline_payload(root, binary) if binary else {}
    files = {target(root, dest): ((SOURCE / src).read_bytes(), mode)
             for src, (dest, mode) in FILES.items()}
    for path in extras:
        target(root, path)
    for name in ("gamebird-identity", "gamebird-access"):
        subprocess.run(["/usr/sbin/visudo", "-cf", SOURCE / "packaging/sudoers" / name], check=True)
    for path, (content, mode) in files.items():
        write(path, content, mode)
    # These units have boot conditions. Never start a listener at install time.
    subprocess.run(["systemctl", f"--root={root}", "enable", *UNITS], check=True)
    for unit in UNITS:
        if not (root / "etc/systemd/system/multi-user.target.wants" / unit).is_symlink():
            raise ValueError(f"Missing boot link for {unit}")
    for path, (content, mode) in extras.items():
        write(root / path, content, mode)
    if binary:
        manifest = "".join(f"{digest(path.read_bytes())}  {path.relative_to(root)}\n"
                           for path in [*files, *(root / path for path in extras)])
        write(target(root, "etc/gamebird/setup-build.sha256"), manifest.encode(), 0o644)
    print("Verified Game Bird setup files on", root)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--shell", type=Path, help="Matching ARM executable for an offline kit")
    options = parser.parse_args()
    try:
        if os.geteuid() != 0:
            raise PermissionError("Run the installer as root")
        if options.shell and not options.root.is_mount():
            raise ValueError("The offline root partition is not mounted")
        install(options.root, options.shell)
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
