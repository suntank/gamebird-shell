#!/usr/bin/python3 -I
"""Verify a Game Bird share from a separate Linux LAN client with smbclient."""

import argparse
import getpass
import ipaddress
import os
from pathlib import Path
import re
import secrets
import shutil
import subprocess
import sys
import tempfile
import warnings


def private_address(value):
    try:
        address = ipaddress.IPv4Address(value)
    except ValueError:
        raise argparse.ArgumentTypeError("Enter the IPv4 address shown on the handheld") from None
    if not any(address in ipaddress.IPv4Network(block) for block in
               ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16", "169.254.0.0/16")):
        raise argparse.ArgumentTypeError("Expected a private or link-local IPv4 address")
    return str(address)


def check_share(client, ip):
    with tempfile.TemporaryDirectory() as path, os.fdopen(os.memfd_create("smb-login"), "w+b") as login:
        # Never fall back to an echoed prompt. The auth file exists only in
        # this anonymous memory fd. No command line, history or disk copies.
        with warnings.catch_warnings():
            warnings.simplefilter("error", getpass.GetPassWarning)
            password = getpass.getpass("Samba password for gamebird (input hidden): ")
        if not re.fullmatch(r"[!-~][ -~]{8,62}[!-~]", password):
            raise ValueError("Expected 10-64 printable ASCII characters, no outer spaces")
        os.fchmod(login.fileno(), 0o600)
        login.write(("username = gamebird\npassword = " + password + "\n").encode("ascii"))
        del password
        login.seek(0)
        sample = secrets.token_bytes(128)
        name = f"gb-check-{secrets.token_hex(16)}.txt"
        directory = Path(path)
        (directory / "sample").write_bytes(sample)
        # Use one fresh connection with explicit credentials. Do not use
        # shell quoting or reuse a desktop's cached SMB session.
        command = [client, f"//{ip}/GameBird", "--use-kerberos=off", "-A", "/dev/stdin",
                   "-c", f"put sample {name}; get {name} received; del {name}"]
        try:
            result = subprocess.run(command, cwd=directory, stdin=login,
                                    capture_output=True, timeout=45)
        except subprocess.TimeoutExpired:
            raise RuntimeError(f"Timed out. Check Wi-Fi and remove {name} if left behind.") from None
        received = directory / "received"
        if result.returncode or not received.is_file() or received.read_bytes() != sample:
            # Only report a known status code, never arbitrary client output.
            status = re.search(rb"\bNT_STATUS_[A-Z0-9_]{1,64}\b", result.stderr + result.stdout)
            reason = status.group().decode("ascii") if status else "connection or copy failed"
            raise RuntimeError(f"{reason}. Check Samba, address and account. Remove {name} if left behind.")
        print("Passed a fresh gamebird login, write, byte-for-byte read and delete.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ip", type=private_address, help="IPv4 address shown in Network Access")
    args = parser.parse_args()
    client = shutil.which("smbclient")
    if not client or not hasattr(os, "memfd_create"):
        parser.error("Requires Linux with smbclient and Python 3.8 or newer")
    try:
        check_share(client, args.ip)
    except (getpass.GetPassWarning, EOFError, KeyboardInterrupt):
        sys.exit("Cancelled or no private terminal available")
    except (ValueError, OSError, RuntimeError) as error:
        sys.exit(str(error))


if __name__ == "__main__":
    main()
