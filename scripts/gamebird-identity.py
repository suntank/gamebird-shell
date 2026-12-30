#!/usr/bin/python3 -I
"""Persist the device name, time zone and Wi-Fi region across RAM overlays."""

from contextlib import contextmanager, nullcontext
import fcntl
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import tempfile


DATA = Path("/data")
ETC = Path("/etc")
ZONES = Path("/usr/share/zoneinfo")
COMMANDS = {
    "hostname": ("/usr/bin/hostnamectl", "--no-ask-password", "hostname"),
    "timezone": ("/usr/bin/timedatectl", "--no-ask-password", "set-timezone"),
    "country": ("/usr/sbin/iw", "reg", "set"),
}
ENV = {"LC_ALL": "C", "PATH": "/usr/sbin:/usr/bin"}


def validate(key, value):
    if key == "hostname":
        if (not re.fullmatch(r"[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?", value)
                or value.lower() in {"localhost", "localhost6"}):
            raise ValueError("Invalid device name")
        return value.lower()

    if key == "country":
        if re.fullmatch(r"[A-Z]{2}", value):
            with (ZONES / "iso3166.tab").open(encoding="utf-8") as countries:
                if any(line.startswith(value + "\t") for line in countries):
                    return value
        raise ValueError("Invalid Wi-Fi country")

    if (not re.fullmatch(r"[A-Za-z][A-Za-z0-9_+-]*(?:/[A-Za-z0-9_+-]+)*", value)
            or len(value) > 128 or value.startswith(("posix/", "right/"))):
        raise ValueError("Invalid time zone")
    zone = ZONES / value
    if zone.is_file() and zone.resolve().is_relative_to(ZONES):
        with zone.open("rb") as handle:
            if handle.read(4) == b"TZif":
                return value
    raise ValueError("Unknown time zone")


def secure_directory(path):
    info = path.lstat()
    if not stat.S_ISDIR(info.st_mode) or info.st_uid != os.geteuid() or info.st_mode & 0o022:
        raise PermissionError(f"Unsafe storage directory {path}")


@contextmanager
def state_directory(create):
    if not DATA.is_mount():
        raise OSError("GameBird data partition is not mounted")
    system = DATA / "system"
    secure_directory(DATA)
    secure_directory(system)
    state = system / "gamebird-identity"
    if create:
        state.mkdir(mode=0o700, exist_ok=True)
    elif not state.exists():
        yield None
        return
    secure_directory(state)
    fd = os.open(state, os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        yield state
    finally:
        os.close(fd)


@contextmanager
def staged(path, text, mode):
    # Reserve space before touching the live system. A failed command
    # leaves the previous files intact, even on a nearly full card.
    with tempfile.NamedTemporaryFile(dir=path.parent, mode="w", delete=False) as handle:
        temporary = Path(handle.name)
        try:
            os.fchmod(handle.fileno(), mode)
            handle.write(text)
            handle.flush()
            os.fsync(handle.fileno())
            yield
            temporary.replace(path)
            fd = os.open(path.parent, os.O_DIRECTORY)
            try:
                os.fsync(fd)
            finally:
                os.close(fd)
        finally:
            temporary.unlink(missing_ok=True)


def apply(key, value):
    # Keep Debian's local resolver entry and any legacy timezone file in
    # sync. systemd owns /etc/hostname, the kernel name and /etc/localtime.
    if key == "hostname":
        hosts = ETC / "hosts"
        text = hosts.read_text() if hosts.exists() else ""
        text, count = re.subn(r"^([ \t]*127\.0\.1\.1[ \t]+)[^\s#]+", r"\g<1>" + value,
                              text, count=1, flags=re.MULTILINE)
        if not count:
            text = text.removesuffix("\n") + "\n127.0.1.1\t" + value + "\n"
        companion = staged(hosts, text, 0o644)
    elif key == "timezone" and (ETC / "timezone").is_file():
        companion = staged(ETC / "timezone", value + "\n", 0o644)
    else:
        companion = nullcontext()
    with companion:
        subprocess.run([*COMMANDS[key], value], check=True, timeout=10, env=ENV)


def restore(state):
    errors = []
    for key in COMMANDS:
        path = state / key
        try:
            if path.is_symlink() or (path.exists() and not path.is_file()):
                raise ValueError("Invalid settings file")
            if path.exists():
                with path.open("r", encoding="ascii") as handle:
                    value = validate(key, handle.read(130).removesuffix("\n"))
                if key == "country":
                    # udev may still be discovering the radio. Load the kernel
                    # regulatory interface before NetworkManager starts.
                    subprocess.run(["/usr/sbin/modprobe", "cfg80211"], check=True, timeout=5, env=ENV)
                apply(key, value)
        except (OSError, ValueError, subprocess.SubprocessError) as error:
            # Failure to restore one setting must not discard the other.
            errors.append(f"{key}: {error}")
    if errors:
        raise ValueError(", ".join(errors))


def main(args):
    if args == ["restore"]:
        with state_directory(create=False) as state:
            if state:
                restore(state)
    elif len(args) == 2 and args[0] in COMMANDS:
        key, raw = args
        value = validate(key, raw)
        with state_directory(create=True) as state:
            with staged(state / key, value + "\n", 0o600):
                apply(key, value)
            if key == "country":
                # Only unblock on an explicit choice. Restore respects a later
                # switch to airplane mode. Scanning also enables Wi-Fi via NM.
                try:
                    subprocess.run(["/usr/sbin/rfkill", "unblock", "wifi"], timeout=2, env=ENV)
                except (OSError, subprocess.TimeoutExpired):
                    pass
    else:
        raise ValueError("Expected restore, hostname NAME, timezone ZONE or country XX")


if __name__ == "__main__":
    try:
        if os.geteuid() != 0:
            raise PermissionError("GameBird identity requires root")
        main(sys.argv[1:])
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(f"GameBird identity: {error}")
