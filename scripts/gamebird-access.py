#!/usr/bin/python3 -I
"""Manage the two opt-in LAN services on an overlay-root Game Bird."""

import fcntl
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import tempfile


DATA = Path("/data")
STATE = DATA / "system/gamebird-access"
ROM_ROOT = DATA / "gamebird-shell/roms"
SHADOW = Path("/etc/shadow")
SMB_CONFIG = "/etc/gamebird/smb.conf"
CONFIG = {"samba": SMB_CONFIG, "ssh": "/etc/gamebird/sshd_config"}
TOOLS = {"samba": ("/usr/sbin/smbd", "/usr/bin/smbpasswd"),
         "ssh": ("/usr/sbin/sshd", "/usr/bin/ssh-keygen", "/usr/bin/openssl")}
STOCK = {"samba": ("smbd.service", "samba-ad-dc.service"),
         "ssh": ("ssh.service", "ssh.socket")}
LOGIN = re.compile(rb"gamebird:\$6\$[./0-9A-Za-z]{1,16}\$[./0-9A-Za-z]{86}:1:0:99999:7:::\n")


def run(*argv, data=b"", allowed=(0,)):
    # No credentials in process lists, journal lines, or diagnostics.
    result = subprocess.run(argv, cwd="/", input=data, capture_output=True, timeout=25,
                            env={"PATH": "/usr/sbin:/usr/bin", "LC_ALL": "C"})
    if result.returncode not in allowed:
        raise RuntimeError("Service command failed")
    return result.stdout


def active(*units):
    states = run("/usr/bin/systemctl", "is-active", *units, allowed=(0, 3, 4))
    return any(s in (b"active", b"activating", b"reloading") for s in states.splitlines())


def require_directory(directory, private=False):
    info = directory.lstat()
    if (not stat.S_ISDIR(info.st_mode) or info.st_uid != os.geteuid()
            or info.st_mode & (0o077 if private else 0o022)):
        raise RuntimeError("Unsafe service storage")


def require_private_file(path):
    info = path.lstat()
    if not stat.S_ISREG(info.st_mode) or info.st_uid != os.geteuid() or info.st_mode & 0o077:
        raise RuntimeError("Unsafe service credentials")


def sync_state():
    fd = os.open(STATE, os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)


def check_storage():
    if not DATA.is_mount():
        raise RuntimeError("Persistent storage unavailable")
    require_directory(DATA)
    require_directory(DATA / "system")
    if STATE.exists() or STATE.is_symlink():
        require_directory(STATE, private=True)


def check_service(service):
    check_storage()
    if (not Path(CONFIG[service]).is_file()
            or not all(os.access(tool, os.X_OK) for tool in TOOLS[service])):
        raise RuntimeError("Service unavailable")
    if active(*STOCK[service]):
        raise RuntimeError("Conflicting network service")
    run("/usr/bin/systemctl", "is-enabled", "--quiet", f"gamebird-{service}.service")
    if service == "samba" and (not ROM_ROOT.is_dir() or ROM_ROOT.resolve() != ROM_ROOT):
        raise RuntimeError("ROM folder unavailable")


def read_password(stream):
    line = stream.readline(66)
    if not re.fullmatch(rb"[!-~][ -~]{8,62}[!-~]\n", line):
        raise RuntimeError("Invalid password")
    return line


def provision(service, password):
    if service == "ssh":
        digest = run("/usr/bin/openssl", "passwd", "-6", "-stdin", data=password)
        # A shadow(5) record private to sshd. The local account stays locked
        # on a clean image, including during credential changes and failures.
        value = b"gamebird:" + digest.rstrip(b"\n") + b":1:0:99999:7:::\n"
        if not LOGIN.fullmatch(value):
            raise RuntimeError("Cannot set login password")
        return value
    directory = STATE / "samba"
    directory.mkdir(mode=0o700, exist_ok=True)
    require_directory(directory, private=True)
    run("/usr/bin/smbpasswd", "-c", SMB_CONFIG, "-s", "-a", "gamebird", data=password * 2)
    return b"ready\n"


def prepare(service, marker):
    # Called by ExecStartPre on *every* start. Never let sshd run against the
    # factory shadow file or smbd fall back to the distribution's user store.
    check_service(service)
    require_private_file(marker)
    value = marker.read_bytes()
    if service == "samba":
        require_directory(STATE / "samba", private=True)
        if value != b"ready\n":
            raise RuntimeError("Missing sharing credentials")
        require_private_file(STATE / "samba/passdb.tdb")
        return
    if not LOGIN.fullmatch(value) or not SHADOW.samefile(marker):
        raise RuntimeError("Missing isolated login credentials")
    key = STATE / "ssh_host_ed25519_key"
    if not key.exists():
        run("/usr/bin/ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", str(key))
    require_private_file(key)


def disable(unit, marker):
    # Revoke boot consent first. Still stop the running service if /data
    # became read-only or disappeared while the service was online.
    try:
        check_storage()
        marker.unlink(missing_ok=True)
        if STATE.exists():
            sync_state()
    finally:
        run("/usr/bin/systemctl", "stop", unit)
    if unit == "gamebird-samba.service" and (STATE / "samba").exists():
        require_directory(STATE / "samba", private=True)
        (STATE / "samba/passdb.tdb").unlink(missing_ok=True)


def manage(service, action, password=None):
    unit = f"gamebird-{service}.service"
    marker = STATE / (service + ".enabled")
    if action == "prepare":
        return prepare(service, marker)
    if action == "disable":
        return disable(unit, marker)
    if action == "status":
        if active(unit):
            print("enabled")
        elif marker.exists() or marker.is_symlink():
            # Always allow turning off a previous opt-in after a boot failure.
            print("failed")
        else:
            check_service(service)
            print("disabled")
        return
    check_service(service)
    # Stop the listener before rotating credentials. Commit consent by
    # atomically publishing the marker only after successful provisioning.
    disable(unit, marker)
    STATE.mkdir(mode=0o700, exist_ok=True)
    value = provision(service, password)
    try:
        with tempfile.NamedTemporaryFile(dir=STATE, delete=False) as staged:
            try:
                staged.write(value)
                staged.flush()
                os.fsync(staged.fileno())
                os.replace(staged.name, marker)
                sync_state()
            finally:
                Path(staged.name).unlink(missing_ok=True)
        run("/usr/bin/systemctl", "start", unit)
        if not active(unit):
            raise RuntimeError("Service did not start")
    except Exception:
        disable(unit, marker)
        raise


def main(argv):
    if (os.geteuid() != 0 or len(argv) != 2 or argv[0] not in CONFIG
            or argv[1] not in ("status", "enable", "disable", "prepare")):
        raise RuntimeError("Invalid service request")
    os.umask(0o077)
    service, action = argv
    if action == "prepare":
        # systemctl start waits for this process while the UI holds the lock.
        return manage(service, action)
    password = read_password(sys.stdin.buffer) if action == "enable" else None
    with open("/run/gamebird-access.lock", "a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        manage(service, action, password)


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except RuntimeError as error:
        sys.exit(str(error))
    except (OSError, subprocess.SubprocessError):
        sys.exit("Service operation failed")
