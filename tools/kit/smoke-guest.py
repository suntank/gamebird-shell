"""Serial diagnostics for the disposable Game Bird VM. No network required."""

import base64
import fcntl
import hashlib
import json
import os
from pathlib import Path
import pwd
import re
import secrets
import sqlite3
import struct
import subprocess
import sys
import time
import tempfile
import zlib


SHELL = Path("/home/gamebird/gamebird-shell")
DATA = Path("/data/system")
EXPECTED = {"drop-grid", "hungry-hatchling", "plastic-platoon-demo"}
USER = ("runuser", "-u", "gamebird", "--")


def log(*values):
    print("GBSMOKE", *values, flush=True)


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


def run(*args, allowed=(0,)):
    result = subprocess.run(args, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=45)
    check(result.returncode in allowed, f"{' '.join(args)} failed: {result.stderr[:300]}")
    return result.stdout.strip()


def storage():
    check(run("findmnt", "-n", "-M", "/", "-o", "FSTYPE") == "overlay", "Missing RAM overlay")
    for target in ("/media/root-ro", "/boot/firmware"):
        check("ro" in run("findmnt", "-n", "-M", target, "-o", "OPTIONS").split(","),
              f"Expected read-only {target}")
    data = run("findmnt", "-n", "-M", "/data", "-o", "SOURCE,FSTYPE,OPTIONS")
    log("DATA", data)
    source, fs, options = data.split()
    check(source == "/dev/mmcblk0p3" and fs == "ext4" and "rw" in options.split(","), "Wrong data mount")
    for name in ("apps", "config", "data", "roms"):
        check((SHELL / name).samefile(Path("/data/gamebird-shell") / name), f"Missing {name} bind")
    card = Path("/sys/class/block/mmcblk0")
    total = int((card / "size").read_text())
    start = int((card / "mmcblk0p3/start").read_text())
    sectors = int((card / "mmcblk0p3/size").read_text())
    details = dict(line.split(":", 1) for line in run("tune2fs", "-l", source).splitlines() if ":" in line)
    fs_sectors = int(details["Block count"]) * int(details["Block size"]) // 512
    log("GROWTH sectors", total, "start", start, "partition", sectors, "ext4", fs_sectors)
    check(start == 22036480 and sectors > 7323648 and 0 <= total - start - sectors < 4096
          and 0 <= sectors - fs_sectors < 4096 and (DATA / "gamebird-data-grown").is_file(),
          "Data partition or ext4 did not expand")


def identity():
    current = Path("/etc/machine-id").read_bytes()
    check(re.fullmatch(rb"[0-9a-f]{32}\n", current) and current == (DATA / "machine-id").read_bytes(),
          "Wrong or unpersisted machine identity")
    check(not Path("/media/root-ro/etc/machine-id").read_bytes(), "Machine ID on protected partition")
    log("ID", hashlib.sha256(current).hexdigest()[:16], "BOOT",
        Path("/proc/sys/kernel/random/boot_id").read_text().strip())


def cartridge_cores():
    check((SHELL / "data/volume").read_bytes() == b"90\n", "Factory volume is not 90%")
    check('pcsx_rearmed_frameskip_type = "auto"' in
          (SHELL / "config/retroarch-pcsx-rearmed-options.cfg").read_text(), "Wrong mounted PS1 profile")
    log("PROFILE", "90% factory state and mounted PS1 options")
    for name in ("mgba", "quicknes", "clownmdemu", "pcsx_rearmed"):
        path = f"/home/gamebird/.config/retroarch/cores/{name}_libretro.so"
        version = run(*USER, "/usr/bin/python3", "-I", "-c",
                      "import ctypes,sys; print(ctypes.CDLL(sys.argv[1]).retro_api_version())", path)
        check(version == "1", f"Invalid libretro ABI for {name}")
        log("LIBRETRO", name, version)


def catalog():
    nest = SHELL / "data/nest"
    for path, key in (("installed_games.json", "id"), ("cache/catalog.json", "slug")):
        games = json.loads((nest / path).read_text())["games"]
        check(len(games) == 3 and {entry[key] for entry in games} == EXPECTED, f"Unexpected {path}")
    database = SHELL / "data/catalog.db"
    for _ in range(45):
        if database.is_file():
            with sqlite3.connect(database.as_uri() + "?mode=ro", uri=True) as db:
                rows = db.execute("SELECT system_id, filename, is_present, is_hidden FROM games").fetchall()
                if len(rows) == 3 and set(rows) == {("apps", f"nest-{slug}.gbgame", 1, 0) for slug in EXPECTED}:
                    ids = {r[0] for r in db.execute("SELECT id FROM systems")}
                    check(ids == {"apps", "gb", "gbc", "gba", "nes", "genesis", "snes", "psx", "n64"},
                          "Incomplete console catalog")
                    log("SYSTEMS", " ".join(sorted(ids)))
                    log("CATALOG", " ".join(sorted(EXPECTED)))
                    covers = dict(db.execute("SELECT g.filename, a.box_art_path FROM games g "
                                             "JOIN assets a ON g.id=a.game_id"))
                    for slug in EXPECTED:
                        path = covers.get(f"nest-{slug}.gbgame")
                        check(path and (SHELL / path).samefile(SHELL / "apps" / f"nest-{slug}.png"),
                              f"Missing or incorrect first-boot cover for {slug}")
                    log("COVERS", len(covers), "launcher icons registered")
                    return
        time.sleep(1)
    raise RuntimeError("Live library did not register exactly three Nest launchers")


def listeners():
    services = ("ssh.service", "ssh.socket", "smbd.service", "nmbd.service", "samba-ad-dc.service",
                "gamebird-ssh.service", "gamebird-samba.service")
    states = run("systemctl", "is-active", *services, allowed=(0, 3, 4)).splitlines()
    log("SERVICES", " ".join(f"{s}={v}" for s, v in zip(services, states)))
    check(len(states) == len(services) and set(states) <= {"inactive", "unknown"}, "Remote service active or failed")
    sockets = run("ss", "-H", "-lnt")
    check(not re.search(r":(?:22|139|445)\s", sockets), "Remote TCP port listening")
    firewall = run("nft", "-n", "list", "table", "inet", "gamebird_hud")
    check('iifname != "lo" udp dport 55355 drop' in firewall, "Missing loopback-only HUD rule")
    log("FIREWALL", "loopback-only HUD")


def menu_permissions():
    access = "/usr/local/lib/gamebird/gamebird-access"
    setup = "/usr/local/lib/gamebird/gamebird-identity"
    allowed = [(setup, "hostname", "sample-bird"), (setup, "timezone", "America/Los_Angeles"),
               ("/usr/sbin/iw", "reg", "get"), (setup, "country", "US"),
               ("/usr/bin/env", "LC_ALL=C", "nmcli", "--colors", "no", "--wait", "65",
                "--ask", "device", "wifi", "connect", "VM Test", "ifname", "wlan0")]
    nm = ("/usr/bin/env", "LC_ALL=C", "nmcli", "--colors", "no", "--wait")
    allowed.extend([(*nm, "8", "radio", "wifi", "on"),
                    (*nm, "20", "-t", "-f", "SSID,SIGNAL,SECURITY,IN-USE,BSSID",
                     "device", "wifi", "list", "ifname", "wlan0", "--rescan", "yes"),
                    (*nm, "15", "device", "disconnect", "wlan0")])
    for unit in ("gamebird-update.service", "gamebird-update-check.service"):
        allowed.append(("/usr/bin/systemctl", "--no-block", "start", unit))
    for service in ("ssh", "samba"):
        allowed.extend((access, service, action) for action in ("status", "enable", "disable"))
        check(run(*USER, "sudo", "-n", access, service, "status") == "disabled",
              f"Unexpected owner-facing {service} status")
    for command in allowed:
        run(*USER, "sudo", "-n", "-l", "--", *command)
    for command in ((access, "ssh", "prepare"), (setup, "restore")):
        run(*USER, "sudo", "-n", "-l", "--", *command, allowed=(1,))
    log("SUDO", len(allowed), "menu actions permitted, boot actions denied")


def pygame():
    version = run(*USER, "env", "PYGAME_HIDE_SUPPORT_PROMPT=1", "python3", "-I",
                  "-c", "import pygame; print(pygame.version.ver)")
    log("PYGAME", version)


def game_assets():
    games = SHELL / "data/nest/games"
    demo = games / "plastic-platoon-demo"
    portrait = (demo / "icon.png").read_bytes()
    check(portrait == (SHELL / "apps/nest-plastic-platoon-demo.png").read_bytes()
          and hashlib.sha256(portrait).hexdigest() ==
          "be4e46209f98030c66f0198be4ca6827510d3dcc703d3ab691ce83e50ca6a0f4",
          "Plastic Platoon soldier portrait missing or mismatched")
    for directory, count in ((games / "hungry-hatchling/sound/music", 11),
                             (demo / "baseq2/music", 7)):
        tracks = list(directory.glob("*.ogg"))
        check(len(tracks) == count, f"Incomplete music folder {directory}")
        for path in tracks:
            with path.open("rb") as stream:
                header = stream.read(64)
            # First Ogg packet follows the page header and its segment table.
            offset = 27 + header[26]
            check(header.startswith(b"OggS") and header[offset:offset + 7] == b"\x01vorbis"
                  and struct.unpack_from("<BI", header, offset + 11) == (2, 48000),
                  f"Expected stereo 48 kHz Vorbis in {path.name}")
    log("ASSETS", "soldier portrait and 18 stereo music tracks")


def framebuffer():
    # Match the six progress bars drawn by the welcome page. Read the
    # actual framebuffer via FBIOGET_VSCREENINFO, including stride/offset.
    for _ in range(45):
        with open("/dev/fb0", "rb", buffering=0) as fb:
            info = fcntl.ioctl(fb, 0x4600, bytes(160))
            width, height, virtual, _, x, y, depth = struct.unpack_from("=7I", info)
            check(depth in (16, 32) and 240 <= width <= 1024 and 240 <= height <= 1024,
                  f"Unexpected VM display {width}x{height}x{depth}")
            step = depth // 8
            pitch = Path("/sys/class/graphics/fb0/stride")
            stride = int(pitch.read_text()) if pitch.is_file() else virtual * step
            fb.seek(y * stride)
            memory = fb.read(height * stride)
            frame = b"".join(memory[row * stride + x * step:row * stride + (x + width) * step]
                             for row in range(height))

        def pixel(px, py):
            size = min(width, height)
            col = (width - size) // 2 + px * size // 240
            row = (height - size) // 2 + py * size // 240
            index = (row * width + col) * step
            if depth == 16:
                return int.from_bytes(frame[index:index + 2], "little")
            b, g, r = frame[index:index + 3]
            return (r & 248) << 8 | (g & 252) << 3 | (b >> 3)

        bars = [pixel(30 + 35 * i, 38) for i in range(6)]
        if bars == [0xfe89] + [0x23b6] * 5:
            break
        time.sleep(1)
    log("SCREEN", width, height, depth)
    encoded = base64.b64encode(zlib.compress(frame)).decode()
    for index in range(0, len(encoded), 192):
        print("GBFRAME " + encoded[index:index + 192])
    check(bars == [0xfe89] + [0x23b6] * 5, f"Welcome progress bar mismatch {bars}")
    check(not (SHELL / "data/setup-v1").exists(), "Setup unexpectedly bypassed")
    for unit in ("gbshell", "gblibd"):
        check(run("systemctl", "is-active", unit) == "active", f"{unit} is not running")
    log("WIZARD", "welcome page visible")


def owner_login(name, password, ip="127.0.0.1"):
    # Only run on the offline VM. Use a private temporary directory on the
    # guest RAM overlay. Nothing here is supplied to either release volume.
    with tempfile.TemporaryDirectory(dir="/etc/gamebird") as tmp:
        directory = Path(tmp)
        if name == "ssh":
            secret = directory / "login"
            secret.touch(mode=0o600)
            secret.write_text(password)
            prompt = directory / "askpass"
            prompt.write_text(f"#!/bin/sh\ncat {secret}\n")
            prompt.chmod(0o700)
            host = (DATA / "gamebird-access/ssh_host_ed25519_key.pub").read_text().split()
            known = directory / "known_hosts"
            known.write_text(f"127.0.0.1 {host[0]} {host[1]}\n")
            response = subprocess.run(["ssh", "-F", "/dev/null", "-o", "StrictHostKeyChecking=yes",
                                       "-o", f"UserKnownHostsFile={known}", "-o", "NumberOfPasswordPrompts=1",
                                       "-o", "PreferredAuthentications=password", "gamebird@127.0.0.1", "id -un"],
                                      env=dict(os.environ, SSH_ASKPASS=str(prompt), SSH_ASKPASS_REQUIRE="force",
                                               DISPLAY=":0"), capture_output=True, text=True,
                                      stdin=subprocess.DEVNULL, start_new_session=True, timeout=60)
            check(response.returncode == 0 and response.stdout.strip() == "gamebird",
                  "Loopback owner login failed")
            log("AUTH", "ssh owner session")
        else:
            sample = directory / "sample.txt"
            sample.write_text("Game Bird isolated login check\n")
            received = directory / "received.txt"
            remote = f"gb-smoke-{secrets.token_hex(8)}.txt"
            owner = pwd.getpwnam("gamebird")
            os.chown(directory, owner.pw_uid, owner.pw_gid)
            sample.chmod(0o644)
            # Match the shell user's smbclient and anonymous credentials fd.
            # Never echo client output or log any part of a password.
            with os.fdopen(os.memfd_create("vm-smb-login"), "w+b") as login:
                os.fchown(login.fileno(), owner.pw_uid, owner.pw_gid)
                os.fchmod(login.fileno(), 0o600)
                login.write(("username = gamebird\npassword = " + password).encode("ascii"))
                login.seek(0)
                result = subprocess.run([*USER, "/usr/bin/smbclient", f"//{ip}/GameBird",
                                         "-A", "/dev/stdin", "-c",
                                         f"pwd; put {sample} {remote}; get {remote} {received}; del {remote}"],
                                        stdin=login, capture_output=True, timeout=60)
            check(result.returncode == 0, f"Samba owner login failed at {ip}")
            check(received.read_bytes() == sample.read_bytes() and not (SHELL / "roms" / remote).exists(),
                  "Samba round trip failed")
            log("AUTH", "samba ROM share round trip", ip)


def service_switches():
    # On the isolated QEMU overlay only, try a real start and stop of each
    # service. No passwords are printed or supplied as command-line arguments.
    if "gamebird.switches=1" not in Path("/proc/cmdline").read_text().split():
        return
    check(Path("/sys/class/net/lo").exists() and len(list(Path("/sys/class/net").iterdir())) == 1,
          "Service smoke test requires a VM without any network adapters")
    before = Path("/etc/shadow").read_bytes()
    errors = []
    for name, port in [("ssh", 22), ("samba", 445)]:
        cmd = (*USER, "sudo", "-n", "/usr/local/lib/gamebird/gamebird-access", name)
        try:
            password = secrets.token_urlsafe(22) + "\n"
            result = subprocess.run([*cmd, "enable"], input=password,
                                    text=True, capture_output=True, timeout=70)
            check(result.returncode == 0, f"Service enable failed ({result.returncode})")
            check(run(*cmd, "status") == "enabled", "Expected enabled service")
            check(f":{port} " in run("ss", "-H", "-ltn"), "Missing TCP listener")
            check(Path("/etc/shadow").read_bytes() == before, "Local accounts changed")
            owner_login(name, password)
            if name == "samba":
                # A private source address exercises the host allowlist on
                # the isolated VM. No external adapters, Wi-Fi or Windows
                # credential caches are involved. Also run check-share.py
                # from a separate client for physical release acceptance.
                ip = "10.0.0.240"
                run("ip", "address", "add", ip + "/32", "dev", "lo")
                try:
                    check(f"src {ip}" in run("ip", "-4", "route", "get", ip),
                          "VM private source address unavailable")
                    owner_login(name, password, ip)
                    password = secrets.token_urlsafe(20) + " #!?$%&=+\n"
                    result = subprocess.run([*cmd, "enable"], input=password,
                                            text=True, capture_output=True, timeout=70)
                    check(result.returncode == 0, "Samba rotation failed")
                    owner_login(name, password, ip)
                    ui = Path("/etc/gamebird/vm-access")
                    if ui.is_file():
                        run(*cmd, "disable")
                        # The optional ARM test renders frames only in memory.
                        # Do not capture or print the password-bearing screen.
                        result = subprocess.run([*USER, str(ui), "--offline-smoke"],
                                                stdin=subprocess.DEVNULL, capture_output=True,
                                                text=True, timeout=600)
                        check(result.returncode == 0, f"Samba UI test failed ({result.returncode})")
                        check(run(*cmd, "status") == "disabled", "UI left Samba enabled")
                        log("SAMBA UI PASS", "generated, rotated, typed, private IPv4 copies, disabled")
                finally:
                    run("ip", "address", "del", ip + "/32", "dev", "lo")
        except Exception as exc:
            errors.append(name)
            log("ENABLE FAILED", name, str(exc))
            subprocess.run(["journalctl", "-b", "--no-pager", "-n", "15", "-u", "gamebird-" + name])
        finally:
            run(*cmd, "disable")
        check(run(*cmd, "status") == "disabled", "Owner disable failed")
        check(f":{port} " not in run("ss", "-H", "-ltn"), "Port still open")
        if name not in errors:
            log("TOGGLED", name, port)
    check(not errors, "Failed to toggle " + " ".join(errors))


if __name__ == "__main__":
    check("gamebird.smoke=1" in Path("/proc/cmdline").read_text().split(), "Only run inside the smoke VM")
    failures = []
    for probe in (storage, identity, framebuffer, catalog, game_assets, cartridge_cores,
                  listeners, menu_permissions, pygame, service_switches):
        try:
            probe()
        except Exception as error:
            failures.append(probe.__name__)
            log("FAIL", probe.__name__, error)
    log("FAILED UNITS", run("systemctl", "--failed", "--no-legend", "--no-pager") or "none")
    if failures:
        subprocess.run(["journalctl", "-b", "--no-pager", "-n", "35", "-u", "gamebird-grow-data",
                        "-u", "nftables", "-u", "gbshell", "-u", "gblibd"])
        sys.exit("GBSMOKE FAILED " + " ".join(failures))
    log("PASS")
