"""Audit tiny unmounted ext4 fixtures with the same tools used for real SD images."""
import hashlib
import json
from pathlib import Path
import runpy
import shutil
import sqlite3
import struct
import subprocess
import sys
import tempfile
import unittest

REPO = Path(__file__).resolve().parents[1]
ICONS = runpy.run_path(str(REPO / "tools/kit/console_art.py"))["ICONS"]
TOOLS = ("mke2fs", "sfdisk", "e2image", "debugfs")
# Synthetic ELF32 ARM EABI hard-float header, never executed.
ARMHF = b"\x7fELF\x01\x01" + bytes(12) + b"\x28\x00" + bytes(16) + struct.pack("<I", 0x05000400) + bytes(12)


@unittest.skipUnless(all(shutil.which(tool) for tool in TOOLS), "requires Linux filesystem tools")
class CheckKitImage(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.work = Path(tmp.name)
        self.root = self.work / "root"
        self.data = self.work / "data"
        self.shell = self.data / "gamebird-shell"
        self.cores = self.data / "retroarch/config/cores"
        self.protected = self.root / "home/gamebird/gamebird-shell"
        self.icons = self.protected / "assets/system-art"
        self.ui = self.protected / "assets/ui"
        self.icons.mkdir(parents=True)
        for name in ICONS:
            shutil.copyfile(REPO / "assets/system-art" / name, self.icons / name)
        self.label = "GAMEBIRD-DATA"
        for directory in (self.root / "etc/systemd/system/multi-user.target.wants",
                          self.data / "system/network-connections", self.data / "system/bluetooth",
                          self.shell / "apps", self.shell / "roms/psx/bios",
                          self.shell / "config/systems.d", self.shell / "data/system-art", self.cores):
            directory.mkdir(parents=True)
        mounts = "".join(f"/data/gamebird-shell/{s} /home/gamebird/gamebird-shell/{s} none bind 0 0\n"
                         for s in ("apps", "config", "roms", "data"))
        (self.root / "etc/fstab").write_text(
            mounts + "/data/retroarch/config /home/gamebird/.config/retroarch none bind 0 0\n")
        (self.root / "etc/shadow").write_text("root:*:0:0:99999:7:::\ngamebird:!:0:0:99999:7:::\n")
        for name in ("mupen64plus_libretro.so", "mupen64plus_gbfast_libretro.so", "gamebird_n64_spi.so",
                     "mgba_libretro.so", "quicknes_libretro.so", "clownmdemu_libretro.so",
                     "pcsx_rearmed_libretro.so", "mupen64plus_next_libretro.so", "mednafen_supafaust_libretro.so"):
            (self.cores / name).write_bytes(ARMHF)
        snes = "usr/lib/arm-linux-gnueabihf/libretro/bsnes_mercury_performance_libretro.so"
        (self.root / snes).parent.mkdir(parents=True)
        (self.root / snes).write_bytes(ARMHF)
        digest = hashlib.sha256(ARMHF).hexdigest()
        licenses = self.shell / "licenses"
        licenses.mkdir()
        (licenses / "core-binaries.sha256").write_text("".join(
            f"{digest}  retroarch/config/cores/{p.name}\n" for p in self.cores.iterdir()))
        motion = "usr/local/lib/gamebird/gamebird_psx_motion.so"
        (self.root / motion).parent.mkdir(parents=True, exist_ok=True)
        (self.root / motion).write_bytes(ARMHF)
        (licenses / "protected-cores.sha256").write_text(f"{digest}  {snes}\n{digest}  {motion}\n")
        source = self.shell / "third-party-source/bsnes-mercury"
        source.mkdir(parents=True)
        (source / "bsnes-mercury-gamebird.tar.xz").write_text("fixture")
        (source.parent / "cartridge-cores.tar.xz").write_text("fixture")
        (source.parent / "supafaust").mkdir()
        (source.parent / "supafaust/supafaust-642d1d1.tar.gz").write_text("fixture")
        (licenses / "cartridge").mkdir()
        for notice in ("README.md", "AGPL-3", "GPL-2", "LGPL-2.1", "MPL-2.0", "inih.txt"):
            (licenses / "cartridge" / notice).write_text("fixture")
        for system in ("gb", "gbc", "gba", "nes", "genesis"):
            (self.shell / "roms" / system).mkdir()
        for path in (REPO / "config/systems.d").glob("*.json"):
            shutil.copyfile(path, self.shell / "config/systems.d" / path.name)
        for path in (REPO / "config").glob("retroarch-*.cfg"):
            shutil.copyfile(path, self.shell / "config" / path.name)
        self.db = sqlite3.connect(self.shell / "data/catalog.db")
        self.addCleanup(self.db.close)
        self.db.executescript((REPO / "src/db/schema.sql").read_text())

    def image(self):
        image = self.work / "card.img"
        with image.open("wb") as f:
            f.truncate(34 * 1024 * 1024)
            f.seek(446)
            for kind, start, size in ((12, 2048, 2048), (131, 4096, 32768), (131, 36864, 32768)):
                f.write(struct.pack("<4xB3xII", kind, start, size))
            f.seek(510)
            f.write(b"\x55\xaa")
        for tree, offset in ((self.root, 2), (self.data, 18)):
            label = self.label if tree == self.data else "rootfs"
            subprocess.run(["mke2fs", "-q", "-t", "ext4", "-F", "-L", label, "-d", tree, "-E",
                            f"offset={offset * 1024 * 1024}", image, "16M"], check=True)
        return image

    def audit(self, image, *flags):
        return subprocess.run([sys.executable, REPO / "tools/check-kit-image.py", image, *flags],
                              text=True, capture_output=True, timeout=90)

    def preload(self):
        base = "/home/gamebird/gamebird-shell"
        nest = self.shell / "data/nest"
        (nest / "cache").mkdir(parents=True)
        registry, catalog = [], []
        for slug in ("drop-grid", "hungry-hatchling", "plastic-platoon-demo"):
            package = nest / "games" / slug
            native = slug == "plastic-platoon-demo"
            package.mkdir(parents=True)
            entry = "launch.sh" if native else "main.py"
            (package / entry).write_text("fixture")
            (package / "game.json").write_text(json.dumps({
                "entrypoint": entry, "runtime": "native" if native else "python3",
                "format_version": 1, "args": ["+menu_main"] if native else ["--fullscreen"]}))
            if native:
                (package / "baseq2").mkdir()
                for file in ("quake2", "ref_gles1.so", "ref_gl1.so", "baseq2/game.so"):
                    (package / file).write_bytes(ARMHF)
                for file in ("LICENSE", "README.txt", "ASSET-LICENSE.md", "asset-provenance.json",
                             "UPSTREAM-README.md", "baseq2/plastic-platoon.pk3", "baseq2/gamebird.cfg",
                             "baseq2/operation-heavy-test.pk3"):
                    (package / file).write_text("fixture")
                (package / "launch.sh").chmod(0o755)
                (package / "quake2").chmod(0o755)
            desc = f"apps/nest-{slug}.gbgame"
            path = f"{base}/data/nest/games/{slug}"
            (self.shell / desc).write_text(json.dumps({
                "id": slug, "title": slug, "package_dir": path, "managed_by": "gamebird-nest",
                "format_version": 1, "save_dir": f"{base}/data/nest/saves/{slug}",
                "log_path": f"{base}/data/nest/logs/{slug}.log"}))
            (self.shell / desc).with_suffix(".png").write_text("fixture")
            registry.append({"id": slug, "title": slug, "install_path": path,
                             "launcher_path": base + "/" + desc, "installed_version": "1.0",
                             "package_format_version": 1,
                             "installed_files": [str(p.relative_to(package)) for p in package.rglob("*")
                                                 if p.is_file()]})
            download = {"version": "1.0", "sha256": "a" * 64, "size_bytes": 10}
            game = {"slug": slug, "title": slug, **download}
            catalog.append(game)
            manifest = "manifest-" + hashlib.sha256(slug.encode()).hexdigest() + ".json"
            (nest / "cache" / manifest).write_text(json.dumps({**game, "download": download}))
        (nest / "installed_games.json").write_text(json.dumps({"games": registry}))
        (nest / "cache/catalog.json").write_text(json.dumps({"games": catalog}))
        self.ledger = self.work / "trusted.sha256"
        self.ledger.write_text("".join(
            f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.relative_to(self.shell)}\n"
            for tree in (self.shell / "apps", nest) for p in tree.rglob("*") if p.is_file()))

    def test_released_preloads_without_history(self):
        self.preload()
        self.ui.mkdir()
        (self.ui / "tweetrix-v2.gbv").write_bytes(b"GBV2fixture")
        image = self.image()
        result = self.audit(image, "--nest-checksums", self.ledger)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.db.close()
        (self.shell / "data/catalog.db").unlink()
        result = self.audit(self.image())
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(self.audit(image, "--empty-library").returncode, 1)

    def test_missing_protected_icons_in_empty_kit(self):
        shutil.rmtree(self.icons)
        (self.shell / "data/system-art").rmdir()
        result = self.audit(self.image(), "--empty-library")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("Missing personal system artwork directory", result.stdout)
        self.assertEqual(result.stdout.count("Missing console icon"), 8, result.stdout)
        for name in ICONS:
            self.assertIn(f"/home/gamebird/gamebird-shell/assets/system-art/{name}", result.stdout)

    def test_tampered_icons_logos_and_wallpaper(self):
        self.preload()
        (self.icons / "gb-icon.png").unlink()
        (self.icons / "gbc-icon.png").write_bytes((self.icons / "gba-icon.png").read_bytes())
        (self.icons / "psx-icon.png").write_bytes(b"tampered")
        (self.icons / "snes-icon.png").write_bytes(b"")
        (self.icons / "nes-icon.png").unlink()
        (self.icons / "nes-icon.png").symlink_to("n64-icon.png")
        (self.icons / "apps-logo.png").write_bytes(b"unapproved logo")
        (self.icons / "hidden").mkdir()
        self.ui.mkdir()
        (self.ui / "systemback.png").write_bytes(b"unapproved wallpaper")
        (self.ui / "tweetrix-v2.gbv").write_bytes(b"unapproved animation")
        result = self.audit(self.image(), "--nest-checksums", self.ledger)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        for message, name in (
                ("Missing console icon", "system-art/gb-icon.png"),
                ("Console icon differs from approved SHA-256", "system-art/gbc-icon.png"),
                ("Console icon differs from approved SHA-256", "system-art/psx-icon.png"),
                ("Expected nonempty regular artwork file", "system-art/snes-icon.png"),
                ("Expected nonempty regular artwork file", "system-art/nes-icon.png"),
                ("Unexpected protected artwork", "system-art/apps-logo.png"),
                ("Unexpected protected artwork", "system-art/hidden"),
                ("Unexpected protected artwork", "ui/systemback.png"),
                ("Invalid Tweetrix screensaver", "ui/tweetrix-v2.gbv")):
            self.assertIn(f"{message} at /home/gamebird/gamebird-shell/assets/{name}", result.stdout)

    def test_denylisted_bytes_are_rejected_even_under_an_allowed_name(self):
        # Exercise the hash denial without retaining noncommercial artwork
        # in the repository. The file name and header alone would pass.
        audit = runpy.run_path(str(REPO / "tools/check-kit-image.py"))
        fixture = b"GBV2synthetic restricted bytes"
        audit["PIXEL_TFT"].add(hashlib.sha256(fixture).hexdigest())
        self.ui.mkdir()
        (self.ui / "tweetrix-v2.gbv").write_bytes(fixture)
        root = audit["Partition"](self.image(), 2 * 1024 * 1024, self.work / "audit.ext4")
        issues = []
        audit["check_protected_art"](root, issues)
        self.assertEqual(issues, ["Noncommercial Pixel TFT artwork at "
                                  "/home/gamebird/gamebird-shell/assets/ui/tweetrix-v2.gbv"])

    def test_artwork_overrides_must_be_empty_including_under_mounts(self):
        for base in (self.shell, self.protected, self.root / "data/gamebird-shell"):
            overrides = base / "data/system-art"
            overrides.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(self.icons / "gb-icon.png", overrides / "gb-icon.png")
        (self.shell / "assets/system-art").mkdir(parents=True)
        (self.shell / "assets/system-art/custom.png").touch()
        result = self.audit(self.image(), "--empty-library")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        for base in ("", "/home/gamebird", "/data"):
            self.assertIn(f"Review nonempty {base}/gamebird-shell/data/system-art", result.stdout)
        self.assertIn("Review nonempty /gamebird-shell/assets/system-art", result.stdout)

    def test_bad_preload_and_changed_payload(self):
        self.preload()
        nest = self.shell / "data/nest"
        registry = nest / "installed_games.json"
        registry.write_text(registry.read_text().replace("/home/gamebird", "/tmp/build"))
        app = self.shell / "apps/nest-drop-grid.gbgame"
        app.write_text(app.read_text().replace("nest/saves", "nest/backups"))
        (nest / "games/hungry-hatchling/main.py").write_text("changed")
        native = nest / "games/plastic-platoon-demo"
        (native / "ref_gl1.so").write_bytes(b"wrong platform")
        (native / "launch.sh").chmod(0o644)
        (native / "baseq2/mission.log").write_text("played")
        (self.shell / "roms/psx/bios/bios.bin").write_text("BIOS")
        (self.cores / "gamebird_n64_spi.so").unlink()
        (self.cores / "mupen64plus_next_libretro.so").unlink()
        (self.cores / "mgba_libretro.so").unlink()
        (self.root / "usr/local/lib/gamebird/gamebird_psx_motion.so").unlink()
        (self.shell / "third-party-source/supafaust/supafaust-642d1d1.tar.gz").unlink()
        (self.shell / "config/retroarch-snes-options.cfg").unlink()
        (self.shell / "config/retroarch-genesis.cfg").unlink()
        (self.shell / "third-party-source/cartridge-cores.tar.xz").unlink()
        (self.shell / "data/backup.zip").touch()
        (self.root / "usr/lib/arm-linux-gnueabihf/libretro/bsnes_mercury_performance_libretro.so").write_bytes(
            ARMHF + b"wrong build")
        source = self.shell / "third-party-source/retroarch-bsnes"
        source.mkdir()
        (source / "libretro-bsnes-mercury_094+git20220807.orig.tar.xz").touch()
        result = self.audit(self.image(), "--nest-checksums", self.ledger)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        for expected in ("Incorrect registry paths", "Incorrect library link", "main.py", "ref_gl1.so",
                         "executable permission", "backup, log or save", "ROMs or BIOS", "gamebird_n64_spi.so",
                         "mupen64plus_next", "gamebird_psx_motion.so", "Supafaust core source",
                         "retroarch-snes-options.cfg", "gbc.json", "retroarch-genesis.cfg", "cartridge core source", "loose game files or backups", "protected-cores.sha256",
                         "source archive includes firmware"):
            self.assertIn(expected, result.stdout, result.stdout + result.stderr)

    def test_credentials_and_stale_first_boot_state(self):
        self.label = "WRONG"
        (self.root / "etc/shadow-").write_text("gamebird:!$6$private-hash:0:0:99999:7:::\n")
        for path in (self.root / "var/swap", self.data / "system/swap/swapfile",
                     self.data / "system/machine-id", self.data / "system/gamebird-data-grown",
                     self.root / "data/system/machine-id", self.root / "data/system/gamebird-data-grown",
                     self.root / "home/gamebird/gamebird-shell/backups/old.zip",
                     self.root / "data/gamebird-shell/roms/snes/old.smc"):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        result = self.audit(self.image(), "--empty-library")
        self.assertEqual(result.returncode, 1)
        self.assertNotIn("private-hash", result.stdout + result.stderr)
        for expected in ("GAMEBIRD-DATA", "/etc/shadow-", "/backups", "/data/gamebird-shell/roms",
                         "/var/swap", "/data/system/swap/swapfile"):
            self.assertIn(expected, result.stdout, result.stdout + result.stderr)
        self.assertEqual(result.stdout.count("/data/system/machine-id"), 2)
        self.assertEqual(result.stdout.count("/data/system/gamebird-data-grown"), 2)

    def test_empty_kit_and_original_preload_policy(self):
        for name in ("saves", "logs", "games"):
            (self.shell / "data/nest" / name).mkdir(parents=True)
        image = self.image()
        result = self.audit(image, "--empty-library")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        original = self.audit(image)
        self.assertEqual(original.returncode, 1)
        self.assertIn("Missing package or library entry for drop-grid", original.stdout)

    def test_fresh_opt_in_services_are_allowed(self):
        systemd = self.root / "etc/systemd/system"
        for name in ("gamebird-ssh.service", "gamebird-samba.service", "gamebird-identity.service"):
            (systemd / "multi-user.target.wants" / name).symlink_to("../" + name)
        for name in ("gamebird-access", "gamebird-identity"):
            (self.data / "system" / name).mkdir()
        # Merely installing the distro's units should not fail a clean image.
        (systemd / "ssh.socket").touch()
        (systemd / "smbd.service").touch()
        result = self.audit(self.image(), "--empty-library")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_both_modes_reject_setup_history_credentials_and_stock_listeners(self):
        for name in ("saves", "logs", "games"):
            (self.shell / "data/nest" / name).mkdir(parents=True)
        for path in (self.data / "system/gamebird-access/samba/passdb.tdb",
                     self.data / "system/gamebird-identity/hostname",
                     self.root / "data/system/gamebird-access/ssh.enabled",
                     self.root / "data/system/gamebird-identity/tmpold",
                     self.shell / "data/setup-v1",
                     self.shell / "data/nest/parental_pin.txt",
                     self.root / "home/gamebird/gamebird-shell/data/setup-v1.tmp",
                     self.root / "data/gamebird-shell/data/setup-v1",
                     self.root / "home/gamebird/gamebird/store/.nest-write-123/value"):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text("private fixture")
        systemd = self.root / "etc/systemd/system"
        for path in ("multi-user.target.wants/nmbd.service", "multi-user.target.wants/samba-ad-dc.service",
                     "sockets.target.wants/ssh.socket", "multi-user.target.requires/smbd.service"):
            unit = systemd / path
            unit.parent.mkdir(parents=True, exist_ok=True)
            unit.symlink_to("/usr/lib/systemd/system/" + unit.name)
        image = self.image()
        for flags in ((), ("--empty-library",)):
            with self.subTest(flags=flags):
                result = self.audit(image, *flags)
                self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
                for message in ("/home/gamebird/gamebird-shell/data/setup-v1.tmp", "parental_pin.txt",
                                "Unfinished Nest write", "nmbd.service", "smbd.service",
                                "samba-ad-dc.service", "ssh.socket"):
                    self.assertIn(message, result.stdout, result.stdout + result.stderr)
                for name in ("gamebird-access", "gamebird-identity"):
                    self.assertEqual(result.stdout.count("/data/system/" + name), 2, result.stdout)
                self.assertEqual(result.stdout.count("/data/gamebird-shell/data/setup-v1"), 2, result.stdout)
                self.assertNotIn("private fixture", result.stdout + result.stderr)

    def test_residual_files_and_missing_dependencies(self):
        (self.shell / "data/nest/games/old").mkdir(parents=True)
        (self.shell / "data/nest/installed_games.json").write_text('{"games":[{"id":"old"}]}')
        (self.shell / "apps/nest-old.png").write_text("fixture")
        (self.shell / "roms/psx/bios/bios.bin").write_text("fixture")
        (self.cores / "gamebird_n64_spi.so").unlink()
        (self.shell / "config/systems.d/snes.json").unlink()
        (self.shell / "config/systems.d/apps.json").unlink()
        for file in (self.root / "home/gamebird/gamebird-shell/roms/snes/old game.smc",
                     self.root / "home/gamebird/.config/retroarch/saves/game.srm",
                     self.shell / "data/continue/game/current.auto",
                     self.data / "gamebird-update/work/backup.zip"):
            file.parent.mkdir(parents=True)
            file.write_text("fixture")
        self.db.execute("INSERT INTO launch_overrides(scope_type,scope_id) VALUES ('system', 'n64')")
        self.db.commit()
        result = self.audit(self.image(), "--empty-library")
        self.assertEqual(result.returncode, 1)
        for message in ("nest/games", "/gamebird-shell/roms", "/home/gamebird/gamebird-shell/roms",
                        "retroarch/saves", "gamebird-update/work", "gamebird_n64_spi.so",
                        "mednafen_supafaust", "launch_overrides", ".gbgame", "Nest registrations",
                        "/data/continue", "/gamebird-shell/apps"):
            self.assertIn(message, result.stdout, result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
