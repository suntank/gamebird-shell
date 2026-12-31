#!/usr/bin/env python3
"""Offline checks for a trusted Game Bird raw SD backup. Never mount or modify it."""
import argparse
from contextlib import closing
from functools import cache
import hashlib
import json
from pathlib import Path
import re
import runpy
import shlex
import sqlite3
import subprocess
import sys
import tempfile

HOME = "/home/gamebird"
SHELL = "/gamebird-shell"
NEST = SHELL + "/data/nest"
CORES = HOME + "/.config/retroarch/cores"
GAMES = {"drop-grid": "python3", "hungry-hatchling": "python3", "plastic-platoon-demo": "native"}
CARTRIDGE_CORES = {"gb": "mgba", "gbc": "mgba", "gba": "mgba",
                   "nes": "quicknes", "genesis": "clownmdemu"}
KIT_CORES = {
    **{system: f"{CORES}/{core}_libretro.so" for system, core in CARTRIDGE_CORES.items()},
    "n64": CORES + "/mupen64plus_libretro.so",
    "psx": CORES + "/pcsx_rearmed_libretro.so",
    "snes": CORES + "/mednafen_supafaust_libretro.so",
}
BSNES_FALLBACK = "/usr/lib/arm-linux-gnueabihf/libretro/bsnes_mercury_performance_libretro.so"
PSX_MOTION = "/usr/local/lib/gamebird/gamebird_psx_motion.so"
N64_EXTRAS = ("mupen64plus_gbfast_libretro.so", "gamebird_n64_spi.so",
              "mupen64plus_next_libretro.so")
# Game Bird's own services only run after an owner creates a consent marker.
# The distribution units can start without that check.
STOCK_REMOTE_UNITS = {
    "ssh.service", "sshd.service", "ssh.socket", "sshd.socket",
    "smbd.service", "nmbd.service", "smb.service", "nmb.service",
    "samba.service", "samba-ad-dc.service", "winbind.service",
    "smbd.socket", "nmbd.socket",
}
# Use the same trusted, off-card icon hashes as the kit builder.
ICONS = runpy.run_path(str(Path(__file__).resolve().parent / "kit/console_art.py"))["ICONS"]
# Pixel TFT system icons, logos, wallpaper and packed wallpaper from c6fdc7d.
# Keep the denial independent of names, extensions and the approved list.
PIXEL_TFT = {
    "d114c48c5c631d4fb2057c0cffa3fbc7d3701dfacbfcab2ed901b5ef7574aa51",
    "8654b78e8d5effb6d60ffb0b56e1947fbb598723a1bd8049ae9f96121e056550",
    "ecfb764b76a6010a4c447506ca1f9fb245733e66ab97710e0c5ff9419f17478f",
    "0fc592cf77e6379ec247a713d9a8fc71dd3d4f5b572dba7f62e97cd347c77656",
    "378cdcf7931057c99b70ef2f5ee181f2910029e377ebdb163efa825e251c0676",
    "f0907088784478dd8b7791f4d6386f315ebf9fa61f9800c1cf276b9c4ecac4df",
    "f9d3b4494f7f4308faa4309874b02bcec678de6b205a0858caf00ffbec15868e",
    "dd7774b11d3defa1ea51fc3f88980cd9f2a8434094b5e3e54a661131bf69cfe7",
    "84b092cdc4f0779ca8cb0ee5bc195a0f6cf98122c7b3a5fecaf36bc8544011a5",
    "27d22e7a0a8375ba15b021a47f38e62e9a8c915c3fe31b85d1c568861067adae",
}


def safe(path):
    # debugfs -R has its own command interpreter. Only pass simple absolute paths.
    if not re.fullmatch(r"/[A-Za-z0-9_./+-]*", path) or ".." in path.split("/"):
        raise ValueError("Unexpected path in image metadata")
    return path


class Partition:
    def __init__(self, image, offset, dest):
        subprocess.run(["e2image", "-ra", "-o", str(offset), str(image), str(dest)], check=True)
        self.dest = dest

    def read(self, command, path=None, optional=False):
        request = command if path is None else command + " " + safe(path)
        result = subprocess.run(["debugfs", "-R", request, self.dest],
                                capture_output=True, env={"LC_ALL": "C", "PATH": "/usr/sbin:/usr/bin:/sbin:/bin"})
        errors = [line for line in result.stderr.splitlines() if not line.startswith(b"debugfs ")]
        if optional and not result.returncode and len(errors) == 1 and b"File not found by ext2_lookup" in errors[0]:
            return None
        if result.returncode or errors:
            raise ValueError(f"Unable to inspect {path}")
        return result.stdout

    @cache
    def listing(self, path):
        # Read a directory only once. Checking parent entries also prevents
        # an intermediate symlink from hiding content under a checked path.
        if path != "/":
            parent, name = path.rsplit("/", 1)
            item = (self.listing(parent or "/") or {}).get(name)
            if item is None:
                return None
            if not item[0].startswith("04"):
                raise ValueError(f"Expected directory at {path}")
        raw = self.read("ls -p", path)
        fields = [line.split("/") for line in raw.decode().splitlines() if line]
        if not fields or any(len(f) < 8 for f in fields):
            raise ValueError(f"Invalid directory listing at {path}")
        return {f[5]: (f[2], f[6]) for f in fields if f[5] not in (".", "..") and f[1] != "0"}

    def entries(self, path, optional=False):
        listing = self.listing(path.rstrip("/") or "/")
        if listing is None and not optional:
            raise ValueError(f"Missing directory at {path}")
        return {name: mode for name, (mode, _) in (listing or {}).items()}

    def regular(self, path):
        parent, name = path.rsplit("/", 1)
        item = (self.listing(parent or "/") or {}).get(name)
        return bool(item and item[0].startswith("10") and int(item[1]) > 0)

    def metadata(self, path):
        value = json.loads(self.read("cat", path))
        if not isinstance(value, dict):
            raise ValueError(f"Invalid metadata at {path}")
        return value

    def digests(self, paths):
        # Avoid opening a multi-GB partition once per package file. Dump
        # regular files under numbered names in our private scratch folder.
        with tempfile.TemporaryDirectory(dir=self.dest.parent) as scratch:
            commands = "".join(f"dump {safe(path)} {i}\n" for i, path in enumerate(paths))
            subprocess.run(["debugfs", "-f", "-", self.dest.resolve()], cwd=scratch,
                           input=commands.encode(), capture_output=True, check=True)
            for i, path in enumerate(paths):
                copy = Path(scratch) / str(i)
                yield path, hashlib.sha256(copy.read_bytes()).hexdigest()


def has_files(fs, path, optional=True):
    # Empty system and BIOS directories are expected. Never follow symlinks.
    pending = [path]
    while pending:
        directory = pending.pop()
        for name, mode in fs.entries(directory, optional=optional and directory == path).items():
            if not mode.startswith("04") or not re.fullmatch(r"[A-Za-z0-9_.+-]+", name):
                return True
            pending.append(directory + "/" + name)
    return False


def check_catalog(fs, path, issues):
    if fs.regular(path + "-wal") or fs.regular(path + "-journal"):
        issues.append(f"Uncheckpointed catalog or journal at {path}")
    if not fs.regular(path):
        return
    # Inspect a private copy, including hidden/missing games left by rescans.
    with tempfile.TemporaryDirectory(dir=fs.dest.parent) as scratch:
        db = Path(scratch) / "catalog.db"
        db.write_bytes(fs.read("cat", path))
        with closing(sqlite3.connect(db.resolve().as_uri() + "?immutable=1", uri=True)) as conn:
            for table in ("games", "game_metadata", "assets", "launch_overrides", "jobs"):
                if conn.execute(f"SELECT 1 FROM {table} LIMIT 1").fetchone():
                    issues.append(f"Nonempty {table} in {path}")
            if conn.execute("SELECT 1 FROM systems WHERE launch_template LIKE '%snes9x%'").fetchone():
                issues.append(f"Stale Snes9x configuration in {path}")


def check_first_run(root, data, issues):
    # Look under both mounts too. The root partition can retain old copies
    # that the /data mount and the shell's data bind normally hide.
    def location(fs, path):
        return "/data" + path if fs is data else path + " on protected root"

    for fs, base in ((data, "/system"), (root, "/data/system")):
        entries = fs.entries(base, optional=True)
        for name in ("machine-id", "gamebird-data-grown"):
            if name in entries:
                issues.append(f"Existing first-boot state at {location(fs, base + '/' + name)}")
        for name in ("gamebird-access", "gamebird-identity"):
            path = base + "/" + name
            if name in entries and (not entries[name].startswith("04") or fs.entries(path)):
                issues.append(f"Review device credentials or preferences at {location(fs, path)}")

    for fs, path in ((root, "/var/swap"), (root, "/swapfile"), (root, "/data/system/swap/swapfile"),
                     (data, "/system/swap/swapfile"), (data, "/swapfile")):
        directory, name = path.rsplit("/", 1)
        if name in fs.entries(directory or "/", optional=True):
            issues.append(f"Review saved swap at {location(fs, path)}")
    stores = [(root, HOME + "/gamebird/store")]
    for fs, directory in ((data, SHELL + "/data"), (root, HOME + SHELL + "/data"),
                          (root, "/data" + SHELL + "/data")):
        entries = fs.entries(directory, optional=True)
        for name in ("setup-v1", "setup-v1.tmp"):
            if name in entries:
                issues.append(f"First-run progress at {location(fs, directory + '/' + name)}")
        stores.append((fs, directory + "/nest"))
    for fs, store in stores:
        names = fs.entries(store, optional=True)
        for name in ("parental_pin.txt", "ratings.json", "ratings_pending.json"):
            if name in names:
                issues.append(f"Existing Nest personal data at {location(fs, store + '/' + name)}")
        if any(name.startswith(".nest-write-") for name in names):
            issues.append(f"Unfinished Nest write at {location(fs, store)}")

    # Installed units and their aliases alone do not imply boot activation.
    systemd = "/etc/systemd/system"
    targets = {"multi-user.target.wants"}
    targets.update(name for name in root.entries(systemd)
                   if re.fullmatch(r"[A-Za-z0-9_.+-]+\.target\.(wants|requires|upholds)", name))
    for target in sorted(targets):
        path = systemd + "/" + target
        for name in sorted(STOCK_REMOTE_UNITS.intersection(root.entries(path))):
            issues.append(f"Review enabled network service {name} in {path}")

    # Reject even locked hashes (!$...) that can be copied from a master.
    # Never print account names, password fields, or file contents.
    etc = root.entries("/etc")
    for name in etc:
        if name not in ("shadow", "shadow-", "passwd", "passwd-"):
            if name.startswith(("shadow.", "passwd.")):
                issues.append("Review account database backups under /etc")
            continue
        path = "/etc/" + name
        if not root.regular(path):
            issues.append(f"Cannot verify accounts at {path}")
            continue
        for line in root.read("cat", path).splitlines():
            fields = line.split(b":")
            if len(fields) > 1 and (re.fullmatch(rb"[!*]+", fields[1]) or
                                   (name.startswith("passwd") and fields[1] == b"x")):
                continue
            issues.append(f"Review shared account credentials at {path}")
            break
    if "shadow" not in etc:
        issues.append("Cannot verify locked accounts without /etc/shadow")
    for directory in (HOME, "/root"):
        if {".bash_history", ".zsh_history", ".python_history"} & root.entries(directory, True).keys():
            issues.append(f"Review private history under {directory}")
    for path in ("/var/lib/samba/private/passdb.tdb", "/var/lib/samba/private/secrets.tdb",
                 "/var/lib/dbus/machine-id", "/var/lib/systemd/random-seed"):
        if root.regular(path):
            issues.append(f"Review existing device identity or credentials at {path}")


def armhf(fs, path):
    if not fs.regular(path):
        return False
    header = fs.read("cat", path)[:52]
    return (len(header) == 52 and header[:6] == b"\x7fELF\x01\x01" and
            header[18:20] == b"\x28\x00" and bool(int.from_bytes(header[36:40], "little") & 0x400))


def check_core_records(root, data, issues):
    # The external image digest establishes trust. These on-card records
    # catch partial deployments, including a stock bsnes package replacing
    # the Game Bird build that uses a free sound processor startup program.
    names = set(N64_EXTRAS) | {Path(path).name for path in KIT_CORES.values() if path.startswith(CORES + "/")}
    writable = {"/retroarch/config/cores/" + name for name in names}
    for fs, filename, paths in ((data, "core-binaries.sha256", writable),
                                (root, "protected-cores.sha256", {BSNES_FALLBACK, PSX_MOTION})):
        record = SHELL + "/licenses/" + filename
        if not data.regular(record):
            issues.append(f"Missing core build record {record}")
            continue
        expected = set()
        for path in paths:
            if fs.regular(path):
                expected.add(hashlib.sha256(fs.read("cat", path)).hexdigest() + "  " + path[1:])
        if len(expected) != len(paths) or set(data.read("cat", record).decode().splitlines()) != expected:
            issues.append(f"Emulator binaries do not match {record}")
    sources = SHELL + "/third-party-source"
    if not data.regular(sources + "/supafaust/supafaust-642d1d1.tar.gz"):
        issues.append("Missing Supafaust core source")
    if not data.regular(sources + "/cartridge-cores.tar.xz"):
        issues.append("Missing cartridge core source")
    for notice in ("README.md", "AGPL-3", "GPL-2", "LGPL-2.1", "MPL-2.0", "inih.txt"):
        if not data.regular(SHELL + "/licenses/cartridge/" + notice):
            issues.append("Missing cartridge notice " + notice)
    if not data.regular(sources + "/bsnes-mercury/bsnes-mercury-gamebird.tar.xz"):
        issues.append("Missing Game Bird bsnes-mercury source")
    if any(name.startswith("libretro-bsnes-mercury_") and ".orig.tar" in name
           for name in data.entries(sources + "/retroarch-bsnes", True)):
        issues.append("Stock bsnes-mercury source archive includes firmware")


def check_protected_art(root, issues):
    if ICONS.keys() != {f"{system}-icon.png" for system in KIT_CORES}:
        raise ValueError("Invalid console art inventory")
    assets = HOME + SHELL + "/assets"
    for folder, allowed in (("system-art", ICONS.keys()), ("ui", {"tweetrix-v2.gbv"})):
        directory = assets + "/" + folder
        entries = root.entries(directory, optional=True)
        if folder == "system-art":
            for name in sorted(allowed - entries.keys()):
                issues.append(f"Missing console icon at {directory}/{name}")
        for name in entries:
            if not re.fullmatch(r"[A-Za-z0-9_.+-]+", name):
                issues.append(f"Unexpected artwork name under {directory}")
                continue
            path = directory + "/" + name
            if name not in allowed:
                issues.append(f"Unexpected protected artwork at {path}")
            if not root.regular(path):
                issues.append(f"Expected nonempty regular artwork file at {path}")
                continue
            content = root.read("cat", path)
            digest = hashlib.sha256(content).hexdigest()
            if digest in PIXEL_TFT:
                issues.append(f"Noncommercial Pixel TFT artwork at {path}")
            if folder == "system-art" and name in allowed and digest != ICONS[name]:
                issues.append(f"Console icon differs from approved SHA-256 at {path}")
            if folder == "ui" and name in allowed and not content.startswith(b"GBV2"):
                issues.append(f"Invalid Tweetrix screensaver at {path}")


def check_library(root, data, configured, issues, empty_library):
    if "apps" not in configured:
        issues.append("Nest requires an apps system that launches .gbgame records")
    nest_config = SHELL + "/config/nest.json"
    if data.regular(nest_config):
        nest = data.metadata(nest_config)
        for key in nest:
            if key in ("data_dir", "games_dir", "launchers_dir", "legacy_data_dir", "legacy_games_dir"):
                issues.append(f"Inspect custom Nest location {key} outside the default path checks")
        for key, default in (("api_base_url", "https://dbworker.suntank.workers.dev"),
                             ("cdn_base_url", "https://cdn.gamebird.games")):
            if nest.get(key, default) != default:
                issues.append(f"Review custom Nest endpoint {key}")
    for system, expected in KIT_CORES.items():
        if configured.get(system) != expected:
            issues.append(f"Expected {system} configured with {expected}")
    for system, core in CARTRIDGE_CORES.items():
        if data.listing(SHELL + "/roms/" + system) is None:
            issues.append("Missing ROM folder for " + system)
        profile = "gb" if system == "gbc" else system
        for file in (f"retroarch-{profile}.cfg", f"retroarch-{core}-options.cfg"):
            if not data.regular(SHELL + "/config/" + file):
                issues.append("Missing profile " + file)
    for name in N64_EXTRAS:
        if not armhf(data, "/retroarch/config/cores/" + name):
            issues.append(f"Missing or invalid ARMhf N64 dependency {name}")
    for path in (BSNES_FALLBACK, PSX_MOTION):
        if not armhf(root, path):
            issues.append(f"Missing or invalid ARMhf emulator dependency {path}")
    for cfg in ("retroarch-snes.cfg", "retroarch-snes-options.cfg", "retroarch-psx.cfg"):
        if not data.regular(SHELL + "/config/" + cfg):
            issues.append("Missing profile " + cfg)
    check_core_records(root, data, issues)
    if data.listing(SHELL + "/data/system-art") is None:
        issues.append("Missing personal system artwork directory")

    for fs, base, retroarch in [(root, HOME + SHELL, HOME + "/.config/retroarch"),
                                (root, "/data" + SHELL, "/data/retroarch/config"),
                                (data, SHELL, "/retroarch/config")]:
        # Even an empty per-game folder without a registry entry blocks Nest installs.
        preloads = fs is data and not empty_library
        empty = ["/data/nest/saves", "/data/nest/logs", "/data/continue", "/data/artwork",
                 "/data/system-art", "/backups", "/data/backups", "/roms-backup"]
        if base != HOME + SHELL:
            empty.extend(("/assets/system-art", "/assets/ui"))
        if not preloads:
            empty.extend(("/apps", "/data/nest/games", "/data/nest/cache"))
        for suffix in empty:
            if fs.entries(base + suffix, optional=fs is root or suffix != "/apps"):
                issues.append(f"Review nonempty {base + suffix}")
        for directory in (base, base + "/data", base + "/config", retroarch):
            if any(re.search(r"(?:\.(?:zip|7z|bak|old|tar(?:\.gz)?|rom|sfc|smc|z64|n64|v64|cue|iso|chd|srm|sav)|[-.]backup.*)$",
                             name, re.I) for name in fs.entries(directory, True)):
                issues.append(f"Review loose game files or backups at {directory}")
        registry = base + "/data/nest/installed_games.json"
        if not preloads and fs.regular(registry) and fs.metadata(registry).get("games") != []:
            issues.append(f"Review Nest registrations at {registry}")
        if fs.regular(base + "/data/browse-state"):
            issues.append(f"Saved browse history under {base}")
        try:
            check_catalog(fs, base + "/data/catalog.db", issues)
        except sqlite3.Error:
            issues.append(f"Cannot verify catalog contents under {base}/data")
        if has_files(fs, base + "/roms", optional=fs is root):
            issues.append(f"Review ROMs or BIOS files under {base}/roms")
        for suffix in ("saves", "states", "screenshots", "playlists", "thumbnails", "system",
                       "bios", "backups"):
            if has_files(fs, retroarch + "/" + suffix):
                issues.append(f"Review RetroArch files under {retroarch}/{suffix}")
        for name in fs.entries(retroarch, True):
            if name.endswith(".lpl") and fs.regular(retroarch + "/" + name):
                issues.append(f"Review RetroArch history at {retroarch}/{name}")

    for path in ("/build-sources", "/pp-bench", "/gamebird-deploy", "/gamebird-wifi-work",
                 "/gamebird-manual-deploy", "/gamebird-update/work", "/gamebird-update/backups",
                 "/backups", "/roms", "/bios", "/retroarch/saves", "/retroarch/states"):
        if data.entries(path, True):
            issues.append(f"Review build or deployment files under /data{path}")
    for path in (HOME + "/gamebird/store", HOME + "/gamebird/games", HOME + SHELL + "/.git",
                 HOME + SHELL + "/build/CMakeFiles", HOME + "/.local/share/gamebird-shell"):
        if has_files(root, path):
            issues.append(f"Review legacy data or build files under {path}")
    check_protected_art(root, issues)
    lower = HOME + SHELL + "/config/systems.d"
    for name in root.entries(lower, True):
        if name.endswith(".json") and b"snes9x" in root.read("cat", lower + "/" + name).lower():
            issues.append(f"Snes9x configured under {lower}/{name}")


def inventory(fs, directory, issues):
    """Relative file names and modes, without following links or unsafe names."""
    pending = [""]
    files = {}
    while pending:
        prefix = pending.pop()
        for name, mode in fs.entries(directory + "/" + prefix, optional=not prefix).items():
            if not re.fullmatch(r"[A-Za-z0-9_.+-]+", name):
                issues.append(f"Unsafe name under {directory}")
                continue
            if mode.startswith("04"):
                pending.append(prefix + name + "/")
            elif mode.startswith("10"):
                files[prefix + name] = mode
            else:
                issues.append(f"Unexpected link or special file under {directory}")
    return files


def check_nest(data, issues, checksums):
    nest = inventory(data, NEST, issues)
    apps = inventory(data, SHELL + "/apps", issues)
    if set(data.entries(NEST + "/games", True)) - GAMES.keys():
        issues.append("Unexpected installed games or package backups")
    expected_apps = {f"nest-{slug}.{ext}" for slug in GAMES for ext in ("gbgame", "png")}
    if set(data.entries(SHELL + "/apps", True)) - expected_apps:
        issues.append("Unexpected app entries")
    for file in nest:
        if not (file.startswith("games/") or file == "installed_games.json" or
                re.fullmatch(r"cache/(catalog\.json|(?:manifest|page)-[0-9a-f]{64}\.json|images/[0-9a-f]{64}\.png)", file)):
            issues.append("Unexpected saved data or backup under " + NEST)
            break

    def index(file, key):
        rows = data.metadata(NEST + "/" + file).get("games", []) if file in nest else []
        result = {r.get(key): r for r in rows if isinstance(r, dict)}
        if set(result) != set(GAMES) or len(rows) != len(GAMES):
            issues.append("Missing or unexpected registrations in " + file)
        return result

    registry = index("installed_games.json", "id")
    catalog = index("cache/catalog.json", "slug")
    for slug, runtime in GAMES.items():
        prefix = "games/" + slug + "/"
        package = NEST + "/" + prefix[:-1]
        record = f"nest-{slug}.gbgame"
        if prefix + "game.json" not in nest or record not in apps:
            issues.append(f"Missing package or library entry for {slug}")
            continue
        icon = f"nest-{slug}.png"
        if icon not in apps or not data.regular(SHELL + "/apps/" + icon):
            issues.append(f"Missing app icon for {slug}")
        app = data.metadata(SHELL + "/apps/" + record)
        if (app.get("id") != slug or app.get("package_dir") != HOME + package or
                app.get("format_version") != 1 or app.get("managed_by") != "gamebird-nest" or
                app.get("save_dir") != HOME + NEST + "/saves/" + slug or
                app.get("log_path") != HOME + NEST + "/logs/" + slug + ".log"):
            issues.append(f"Incorrect library link for {slug}")

        installed = registry.get(slug, {})
        listed = installed.get("installed_files", [])
        files = {file[len(prefix):]: mode for file, mode in nest.items() if file.startswith(prefix)}
        if (installed.get("install_path") != HOME + package or installed.get("package_format_version") != 1 or
                installed.get("launcher_path") != HOME + SHELL + "/apps/" + record or
                len(listed) != len(files) or set(listed) != set(files)):
            issues.append(f"Incorrect registry paths or package contents for {slug}")
        if any(re.search(r"\.(?:zip|7z|bak|old|log|rom|sfc|smc|z64|n64|v64|gba|cue|bin|iso|chd|srm|sav|state\d*|auto)$", f, re.I)
               for f in files):
            issues.append(f"Unexpected ROM, backup, log or save under {slug}")

        # This metadata drives offline browsing and Nest's live update check.
        # Only a trusted external digest list can attest to the actual bytes.
        cached = catalog.get(slug, {})
        file = "cache/manifest-" + hashlib.sha256(slug.encode()).hexdigest() + ".json"
        release = data.metadata(NEST + "/" + file) if file in nest else {}
        download = release.get("download", {})
        version = installed.get("installed_version")
        if (not version or version != cached.get("version") or version != release.get("version") or
                version != download.get("version") or release.get("slug") != slug or
                not installed.get("title") or installed["title"] != app.get("title") or
                installed["title"] != cached.get("title") or installed["title"] != release.get("title") or
                not re.fullmatch(r"[0-9a-f]{64}", download.get("sha256", "")) or
                download.get("sha256") != cached.get("sha256") or
                download.get("size_bytes", 0) <= 0 or download.get("size_bytes") != cached.get("size_bytes")):
            issues.append(f"Missing or inconsistent Nest release metadata for {slug}")

        game = data.metadata(package + "/game.json")
        entry = "main.py" if runtime == "python3" else "launch.sh"
        args = ["--fullscreen"] if runtime == "python3" else ["+menu_main"]
        if (game.get("runtime") != runtime or game.get("format_version") != 1 or
                game.get("args") != args or game.get("entrypoint") != entry or
                entry not in files or not data.regular(package + "/" + entry)):
            issues.append(f"Check runtime, manifest or entrypoint for {slug}")
        if slug == "plastic-platoon-demo":
            for name in ("launch.sh", "quake2"):
                if not int(files.get(name, "0"), 8) & 0o100:
                    issues.append(f"Missing executable permission for {slug}/{name}")
            for binary in ("quake2", "baseq2/game.so", "ref_gl1.so", "ref_gles1.so"):
                if binary not in files or not armhf(data, package + "/" + binary):
                    issues.append(f"Missing or invalid ARMhf Plastic Platoon binary {binary}")
            for name in ("LICENSE", "README.txt", "ASSET-LICENSE.md", "asset-provenance.json",
                         "UPSTREAM-README.md", "baseq2/plastic-platoon.pk3", "baseq2/gamebird.cfg"):
                if name not in files or not data.regular(package + "/" + name):
                    issues.append(f"Missing Plastic Platoon asset or attribution {name}")

    if checksums is not None:
        trusted = {}
        for line in checksums.read_text().splitlines():
            digest, sep, file = line.partition("  ")
            if not sep or not re.fullmatch(r"[0-9a-f]{64}", digest) or file in trusted:
                raise ValueError("Invalid Nest checksum list")
            trusted[file] = digest
        actual = {"apps/" + file for file in apps} | {"data/nest/" + file for file in nest}
        if actual != trusted.keys():
            issues.append("Nest file set differs from trusted checksums")
        paths = [SHELL + "/" + file for file in sorted(actual & trusted.keys())]
        for path, digest in data.digests(paths):
            file = path.removeprefix(SHELL + "/")
            if digest != trusted[file]:
                issues.append("Nest file differs from trusted checksum for " + file)


def inspect(root, data, empty_library=False, checksums=None):
    issues = []
    if not re.search(rb"(?m)^Filesystem volume name:\s+GAMEBIRD-DATA\s*$", data.read("stats")):
        issues.append("Expected GAMEBIRD-DATA volume label")
    fstab = root.read("cat", "/etc/fstab").decode()
    binds = {tuple(line.split()[:2]) for line in fstab.splitlines() if line.startswith("/data/")}
    for suffix in ("apps", "config", "data", "roms"):
        path = SHELL + "/" + suffix
        if ("/data" + path, HOME + path) not in binds:
            issues.append(f"Check persistent mount for {path}")
    if ("/data/retroarch/config", HOME + "/.config/retroarch") not in binds:
        issues.append("Unexpected RetroArch mount layout")

    check_first_run(root, data, issues)
    for fs, path in [(data, "/system/network-connections"), (data, "/system/bluetooth"),
                     (root, "/data/system/network-connections"), (root, "/data/system/bluetooth"),
                     (root, "/etc/NetworkManager/system-connections"), (root, "/var/lib/bluetooth"),
                     (root, HOME + "/.ssh"), (root, "/root/.ssh")]:
        if fs.entries(path, optional=fs is root):
            issues.append(f"Review nonempty {path}")
    if root.entries("/var/cache/samba", optional=True):
        issues.append("Existing Samba cache under /var/cache/samba")
    if root.regular("/etc/machine-id"):
        issues.append("Existing machine ID")
    if any(re.fullmatch(r"ssh_host_.*_key(?:\.pub)?", x) for x in root.entries("/etc/ssh", True)):
        issues.append("Existing SSH host keys")

    for fs, path in [(root, CORES), (data, "/retroarch/config/cores"),
                     (root, "/usr/lib/arm-linux-gnueabihf/libretro")]:
        names = fs.entries(path, True)
        if any("snes9x" in n.lower() for n in names):
            issues.append(f"Snes9x distribution review required at {path}")
    configured = {}
    for name in data.entries(SHELL + "/config/systems.d"):
        if not name.endswith(".json"):
            continue
        config = data.metadata(SHELL + "/config/systems.d/" + name)
        if (config.get("id") == "apps" and config.get("launch_type") == "exec"
                and ".gbgame" in config.get("rom_extensions", [])):
            configured["apps"] = "exec"
        if config.get("launch_type") != "retroarch":
            continue
        args = shlex.split(config["launch_template"])
        core = args[args.index("-L") + 1]
        if config.get("id") in KIT_CORES:
            configured[config["id"]] = core
        if core.startswith(CORES + "/"):
            exists = armhf(data, "/retroarch/config/cores/" + core.split("/")[-1])
        elif core.startswith("/usr/"):
            exists = armhf(root, core)
        else:
            exists = False
        if not exists:
            issues.append(f"Missing or unsupported core path for {name}")
        if "snes9x" in core.lower():
            issues.append(f"Snes9x configured in {name}")

    check_library(root, data, configured, issues, empty_library)
    if not empty_library:
        check_nest(data, issues, checksums)
    return issues


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path, help="Uncompressed .img file")
    parser.add_argument("--scratch", type=Path, help="Private temporary workspace on a sparse-capable filesystem")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--nest-checksums", type=Path,
                      help="Trusted external sha256sum list for apps/ and data/nest/")
    mode.add_argument("--empty-library", action="store_true",
                      help="Check an empty retail library instead of the three official Nest preloads")
    args = parser.parse_args()
    image = args.image.resolve(strict=True)
    if not image.is_file():
        parser.error("Expected a regular image file, never a device")
    table = json.loads(subprocess.check_output(["sfdisk", "--json", str(image)]))["partitiontable"]
    parts = table["partitions"]
    if (table["label"] != "dos" or table["unit"] != "sectors" or table["sectorsize"] != 512
            or len(parts) != 3 or [p["type"] for p in parts[1:]] != ["83", "83"]):
        parser.error("Expected Game Bird MBR with boot, ext4 root and ext4 data")
    end = 1
    for part in parts:
        if part["start"] < end or part["size"] < 1:
            parser.error("Invalid partition geometry")
        end = part["start"] + part["size"]
    if end * 512 > image.stat().st_size:
        parser.error("Truncated image")
    print(f"Raw image requires {image.stat().st_size:,} bytes on the destination card.")
    with tempfile.TemporaryDirectory(dir=args.scratch) as scratch:
        root, data = [Partition(image, p["start"] * 512, Path(scratch) / str(i))
                      for i, p in enumerate(parts[1:], 2)]
        issues = inspect(root, data, args.empty_library, args.nest_checksums)
    for issue in issues:
        print("REVIEW", issue)
    print(f"{len(issues)} findings. Manual license, content, first boot and hardware checks still required.")
    return int(bool(issues))


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError, IndexError, TypeError, subprocess.CalledProcessError) as error:
        sys.exit(f"Image audit incomplete ({type(error).__name__}). Check the layout, tools and scratch space.")
