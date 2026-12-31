#!/usr/bin/env python3
"""Stage the protected Game Bird files, writable library, and clean boot files.

Requires prepared ARM binaries, signed OS updates, cleaned emulator builds,
rebuilt initramfs archives and a separately verified Nest install tree.
No mounts, root access or external storage are used here.
"""
import argparse
import hashlib
import json
from pathlib import Path
import runpy
import shutil
import subprocess

REPO = Path(__file__).resolve().parents[2]
SHELL = Path("home/gamebird/gamebird-shell")
ICONS = runpy.run_path(str(REPO / "tools/kit/console_art.py"))["ICONS"]
FILES = ("gbshell", "gblibd", "gblaunch", "gbhud", "gbsplash")
SPLASH = runpy.run_path(str(REPO / "scripts/boot-splash-install.py"))
SETUP = runpy.run_path(str(REPO / "scripts/install-setup.py"))


def write(path, text, mode=0o644):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    path.chmod(mode)


def install(src, dest, mode=0o644):
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(src, dest)
    dest.chmod(mode)


def manifest(root, paths):
    return "".join(hashlib.sha256((root / p).read_bytes()).hexdigest() + "  " + str(p) + "\n"
                   for p in paths)


def stage_console_art(source, shell):
    # The Apps icon is embedded. Source notices, logo files, the ZIP, and
    # user overrides do not belong in the protected console illustration set.
    dest = shell / "assets/system-art"
    dest.mkdir(parents=True)
    for name, expected in ICONS.items():
        icon = source / name
        if icon.is_symlink() or not icon.is_file():
            raise ValueError(f"Missing or linked console icon: {icon}")
        install(icon, dest / name)
        if hashlib.sha256((dest / name).read_bytes()).hexdigest() != expected:
            raise ValueError(f"Unexpected console icon digest: {icon}")


def config(directory):
    ignore = shutil.ignore_patterns("*.local.json", "*.bak*", "*~", ".*")
    shutil.copytree(REPO / "config", directory, ignore=ignore)
    for file in directory.glob("defaults*.json"):
        doc = json.loads(file.read_text())
        doc["ui"]["show_diagnostics"] = False
        write(file, json.dumps(doc, indent=2) + "\n")


def protected(work, arm, dest):
    root = dest / "root"
    shell = root / SHELL
    build = shell / "build"
    for folder in ["apps", "data", "roms"]:
        (shell / folder).mkdir(parents=True)
    config(shell / "config")
    commit = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=REPO).decode().strip()
    if commit.encode() not in (arm / "gbshell").read_bytes():
        raise ValueError("Shell must carry the current base revision")
    motion = "gamebird_psx_motion.so"
    for name in (*FILES, motion):
        contents = (arm / name).read_bytes()
        if (contents[:6] != b"\x7fELF\x01\x01" or contents[18:20] != b"\x28\x00"
                or not int.from_bytes(contents[36:40], "little") & 0x400):
            raise ValueError(f"{name} is not ARMhf")
        target = root / "usr/local/lib/gamebird" if name == motion else build
        install(arm / name, target / name, 0o755)
    image = REPO / "assets/boot/splash.rgb565"
    install(image, shell / "assets/boot/splash.rgb565")
    stage_console_art(REPO / "assets/system-art", shell)
    movie = work / "tweetrix-v2.gbv"
    if movie.exists():
        with movie.open("rb") as stream:
            if stream.read(4) != b"GBV2":
                raise ValueError("Expected pack-saver.py output")
        install(movie, shell / "assets/ui/tweetrix-v2.gbv")
    install(REPO / "scripts/ensure-panel-access.sh", shell / "scripts/ensure-panel-access.sh", 0o755)
    for source, (target, mode) in SETUP["FILES"].items():
        install(REPO / source, root / target, mode)
    for source in (REPO / "packaging/systemd").rglob("*"):
        if source.is_file() and source.suffix in (".conf", ".service", ".timer"):
            install(source, root / "etc/systemd/system" / source.relative_to(REPO / "packaging/systemd"))
    for name in ["gamebird-update", "gamebird-wifi"]:
        install(REPO / "packaging/sudoers" / name, root / "etc/sudoers.d" / name, 0o440)
    for path in (root / "etc/sudoers.d").iterdir():
        subprocess.run(["visudo", "-cf", path], check=True)
    for source, target in [
        ("scripts/gamebird-grow-data.py", "usr/local/lib/gamebird/gamebird-grow-data"),
        ("scripts/gamebird-updater.sh", "usr/local/lib/gamebird/gamebird-updater"),
        ("scripts/gbshell-start.sh", SPLASH["LAUNCHER"]),
        ("scripts/tv-mode-manager.sh", SPLASH["TV_MANAGER"]),
        ("packaging/initramfs/gamebird-machine-id", "etc/initramfs-tools/scripts/init-bottom/gamebird-machine-id"),
        ("packaging/initramfs/gamebird-splash-hook", SPLASH["HOOK"]),
        ("packaging/initramfs/gamebird-splash-top", SPLASH["RUNTIME"]),
    ]:
        install(REPO / source, root / target, 0o755)
    install(REPO / "packaging/udev/99-gamebird-panel-access.rules",
            root / "etc/udev/rules.d/99-gamebird-panel-access.rules")
    install(REPO / "packaging/gamebird-hud.nft", root / "etc/gamebird/gamebird-hud.nft")
    install(arm / "gbsplash", root / SPLASH["BINARY"], 0o755)
    install(image, root / SPLASH["IMAGE"])
    write(root / "etc/gamebird/kit", "kit_profile_version=1\n")
    write(root / SPLASH["CONF"], "GBSPLASH_MODULES='spi_bcm2835 panel_mipi_dbi'\nGBSPLASH_FIRMWARE_FILE='panel.bin'\n")
    paths = [item for item in SPLASH["OWNED_FILES"] if item != SPLASH["RECEIPT"]]
    receipt = manifest(root, paths)
    write(root / SPLASH["RECEIPT"], receipt)
    write(build / "boot-splash.sha256", receipt)
    write(build / "shell-commit", commit + "\n")
    write(build / "shell-payload.sha256", manifest(build, [
        "shell-commit", *FILES, "boot-splash.sha256", "../assets/boot/splash.rgb565",
        *("../assets/system-art/" + name for name in ICONS)]))
    state = {"format": 1, "originals": {n: False for n in SPLASH["OWNED_FILES"]},
             "owns_boot_block": False,
             "panel": {"modules": ["spi_bcm2835", "panel_mipi_dbi"], "firmware": "panel.bin"}}
    # Preserve only the current service entry points for splash uninstall.
    # Nothing in this directory comes from a previous device installation.
    for name in [SPLASH[k] for k in ("LAUNCHER", "TV_MANAGER", "SHELL_SERVICE", "LIBRARY_SERVICE")]:
        state["originals"][name] = True
        install(root / name, root / SPLASH["STATE_DIR"] / "original" / name,
                (root / name).stat().st_mode & 0o777)
    write(root / SPLASH["STATE_DIR"] / "state.json", json.dumps(state, indent=2) + "\n", 0o600)
    for version in (6, 7, 8):
        name = f"initrd.img-6.12.47+rpt-rpi-v{version}"
        install(work / "initwork" / name, root / "boot" / name)
    for path in root.rglob("*"):
        if path.is_dir():
            path.chmod(0o755)
    write(root / "etc/gamebird/kit-build.sha256", manifest(root, sorted(
        path.relative_to(root) for path in root.rglob("*") if path.is_file())))
    root.chmod(0o755)


def writable(work, dest):
    source = work / "emulator-payload"
    shutil.copytree(source, dest)
    shell = dest / "gamebird-shell"
    config(shell / "config")
    shutil.copytree(work / "nest/image", shell, dirs_exist_ok=True)
    subprocess.run(["sha256sum", "-c", "--quiet", work / "nest/image.sha256"], cwd=shell, check=True)
    overrides = shell / "data/system-art"
    overrides.mkdir(parents=True, exist_ok=True)
    if overrides.is_symlink() or any(overrides.iterdir()):
        raise ValueError("Factory system artwork overrides must be empty")
    write(shell / "data/volume", "90\n")
    for name in ["n64", "psx/bios", "snes", "gb", "gbc", "gba", "nes", "genesis"]:
        (shell / "roms" / name).mkdir(parents=True)
    retro = dest / "retroarch/config"
    for folder in ("saves", "states", "system", "screenshots", "playlists", "config", "thumbnails"):
        (retro / folder).mkdir(exist_ok=True)
    write(retro / "retroarch.cfg",
          'config_save_on_exit = "false"\n'
          'savefile_directory = "~/.config/retroarch/saves"\n'
          'savestate_directory = "~/.config/retroarch/states"\n'
          'screenshot_directory = "~/.config/retroarch/screenshots"\n'
          'system_directory = "~/.config/retroarch/system"\n'
          'history_list_enable = "false"\n')
    for name in ("network-connections", "bluetooth", "rfkill", "alsa", "timesync"):
        (dest / "system" / name).mkdir(parents=True)
    write(dest / "system/timesync/clock", "")
    for path in dest.rglob("*"):
        if path.is_symlink():
            raise ValueError(f"Unexpected symlink {path}")
        if path.is_dir():
            path.chmod(0o755)
    for name in ("network-connections", "bluetooth"):
        (dest / "system" / name).chmod(0o700)


def boot(work, dest):
    for source in (work / "firmware").iterdir():
        name = source.name
        if name == "overlays":
            for item in source.iterdir():
                if item.suffix in (".dtbo", ".dtb") or item.name == "README":
                    install(item, dest / name / item.name)
        elif name in {"bootcode.bin", "config.txt", "issue.txt", "LICENCE.broadcom"} or (
                source.suffix in (".img", ".elf", ".dat", ".dtb")):
            install(source, dest / name)
    for name in ("initramfs", "initramfs7", "initramfs8"):
        install(work / "initwork" / name, dest / name)
    cmdline = (work / "firmware/cmdline.txt").read_text().split()
    if "root=PARTUUID=93a62def-02" not in cmdline or "overlayroot=tmpfs:recurse=0" not in cmdline:
        raise ValueError("Unexpected boot configuration")
    keep = [arg for arg in cmdline if not arg.startswith(("console=serial", "cfg80211.ieee80211_regdom="))]
    write(dest / "cmdline.txt", " ".join(keep) + " quiet loglevel=3 logo.nologo vt.global_cursor_default=0\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("work", type=Path)
    parser.add_argument("part", choices=["boot", "protected", "writable"])
    parser.add_argument("--arm", type=Path, help="ARMhf build directory")
    args = parser.parse_args()
    work = args.work.resolve(strict=True)
    dest = work / "staging" / args.part
    if dest.exists():
        parser.error("Use a fresh staging directory")
    if args.part == "protected":
        if not args.arm:
            parser.error("The protected root requires --arm")
        protected(work, args.arm, dest)
    else:
        (writable if args.part == "writable" else boot)(work, dest)
