"""Exercise the real kit migrator with tiny, isolated stand-ins for both downloads."""
import hashlib
import importlib.util
import json
from pathlib import Path
import shutil
import tarfile
import tempfile
import unittest
from types import SimpleNamespace
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("kit", ROOT / "scripts/upgrade-kit.py")
kit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(kit)
CORE = "data/retroarch/config/cores/mednafen_supafaust_libretro.so"
BSNES = "usr/lib/arm-linux-gnueabihf/libretro/bsnes_mercury_performance_libretro.so"
PROFILE = "data/gamebird-shell/config/systems.d/snes.json"


def sha(data):
    return hashlib.sha256(data).hexdigest()


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


class UpgradeTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.base = Path(temp.name)
        self.root = self.base / "root"
        self.work = self.base / "work"
        self.work.mkdir()
        self.config = self.root / "data/gamebird-shell/config"
        write(self.root / "etc/gamebird/kit", b"kit_profile_version=1\n")
        write(self.root / BSNES, b"old")
        write(self.root / PROFILE, b"previous")
        self.archive = self.base / "components.tar.xz"
        components = {BSNES: [sha(b"fixed"), sha(b"old")], CORE: [sha(b"new")],
                      kit.MOVIE: [sha(b"movie")]}
        with tarfile.open(self.archive, "w:xz") as tar:
            for name, data in ((CORE, b"new"), (BSNES, b"fixed")):
                write(self.base / "file", data)
                tar.add(self.base / "file", arcname=name)
        write(self.base / "tweetrix-v2.gbv", b"movie")
        self.downloads = []
        def fetch(args, check):
            self.assertTrue(check)
            self.assertTrue(args[-1].startswith("https://raw.githubusercontent.com/suntank/gamebird-shell/"))
            name = args[-1].split("/")[-1]
            self.downloads.append(name)
            shutil.copyfile(self.base / name, args[-2])
        patches = (patch.object(kit, "COMPONENTS", components),
                   patch.object(kit, "ARCHIVE_SHA", kit.digest(self.archive)),
                   patch.dict(kit.OLD_PROFILES, {"systems.d/snes.json": {sha(b"previous")}}),
                   patch.object(kit.subprocess, "run", fetch),
                   patch.object(kit.shutil, "disk_usage", return_value=SimpleNamespace(free=2**31)),
                   patch.object(kit.os, "geteuid", return_value=1000))
        for item in patches:
            item.start()
            self.addCleanup(item.stop)

    def test_upgrade_and_retry(self):
        paths = ["gamebird-shell/data/nest/saves/plastic-platoon-demo/file",
                 "gamebird-shell/data/nest/games/other/file", "gamebird-shell/data/library.db",
                 "gamebird-shell/config/user_settings.json", "gamebird-shell/config/retroarch-psx.cfg",
                 "gamebird-shell/config/retroarch-input-gamebird.cfg", "gamebird-shell/data/system-art/gb-icon.png",
                 "gamebird-shell/roms/gb/test.gb", "retroarch/config/saves/test.srm",
                 "retroarch/config/states/test.state"]
        for name in paths:
            write(self.root / "data" / name, b"owner")
        kit.prepare(self.root, self.work)
        self.assertFalse((self.root / CORE).exists())
        kit.install(self.root, self.work)
        self.assertFalse(kit.required(self.root))
        self.assertEqual((self.root / PROFILE).read_bytes(), (ROOT / "config/systems.d/snes.json").read_bytes())
        for system in kit.SYSTEMS:
            self.assertTrue((self.root / "data/gamebird-shell/roms" / system).is_dir())
            self.assertTrue((self.config / "systems.d" / (system + ".json")).is_file())
        self.downloads.clear()
        kit.prepare(self.root, self.base)
        kit.install(self.root, self.base)
        self.assertFalse(self.downloads)
        for name in paths:
            self.assertEqual((self.root / "data" / name).read_bytes(), b"owner")

    def test_reuses_movie(self):
        write(self.root / kit.MOVIE, b"movie")
        kit.prepare(self.root, self.work)
        self.assertEqual(self.downloads, ["components.tar.xz"])

    def test_damage_and_short_space_before_changes(self):
        with patch.object(kit.shutil.disk_usage.return_value, "free", 1):
            with self.assertRaises(ValueError):
                kit.prepare(self.root, self.work)
        self.assertFalse(self.downloads)
        self.archive.write_bytes(b"truncated")
        with self.assertRaisesRegex(ValueError, "Bad download"):
            kit.prepare(self.root, self.work)
        self.assertEqual((self.root / BSNES).read_bytes(), b"old")

    def test_changed_after_staging(self):
        kit.prepare(self.root, self.work)
        (self.work / sha(b"new")).write_bytes(b"corrupt")
        with self.assertRaises(ValueError):
            kit.install(self.root, self.work)
        self.assertEqual((self.root / BSNES).read_bytes(), b"old")
        self.assertEqual((self.root / PROFILE).read_bytes(), b"previous")

    def test_preserve_custom_core_and_reject_links(self):
        write(self.root / BSNES, b"custom")
        with self.assertRaisesRegex(ValueError, "Modified component"):
            kit.prepare(self.root, self.work)
        self.assertEqual((self.root / BSNES).read_bytes(), b"custom")
        write(self.root / BSNES, b"old")
        (self.root / "data/retroarch").symlink_to(self.base)
        with self.assertRaises(ValueError):
            kit.prepare(self.root, self.work)
        self.assertFalse(self.downloads)

    def test_write_failure_rolls_back_then_retry(self):
        kit.prepare(self.root, self.work)
        original = kit.replace
        def fault(src, dest, *args):
            if dest == self.root / PROFILE:
                raise OSError("simulated failure")
            original(src, dest, *args)
        with patch.object(kit, "replace", fault), self.assertRaisesRegex(OSError, "simulated"):
            kit.install(self.root, self.work)
        self.assertEqual((self.root / BSNES).read_bytes(), b"old")
        self.assertFalse((self.root / CORE).exists())
        self.assertFalse((self.root / kit.MOVIE).exists())
        self.assertEqual((self.root / PROFILE).read_bytes(), b"previous")
        kit.install(self.root, self.work)
        self.assertFalse(kit.required(self.root))

    def test_no_owner_paths_in_release(self):
        allowed = ("data/gamebird-shell/licenses/", "data/gamebird-shell/third-party-source/",
                   "data/retroarch/config/cores/", "home/gamebird/gamebird-shell/assets/",
                   "usr/lib/arm-linux-gnueabihf/libretro/", "usr/local/lib/gamebird/")
        manifest = json.loads((ROOT / "scripts/kit-components.json").read_text())
        for key in (CORE, BSNES, kit.MOVIE, "usr/local/lib/gamebird/gamebird_psx_motion.so"):
            self.assertIn(key, manifest)
        for name, hashes in manifest.items():
            self.assertTrue(name.startswith(allowed))
            self.assertNotIn("..", Path(name).parts)
            for digest in hashes:
                self.assertRegex(digest, r"^[0-9a-f]{64}$")


if __name__ == "__main__":
    unittest.main()
