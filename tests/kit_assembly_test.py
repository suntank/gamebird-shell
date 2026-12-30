"""Regression tests for the Pi's disk layout and offline staging filters."""
import json
from pathlib import Path
import runpy
import shlex
import struct
import subprocess
import tempfile
import unittest

REPO = Path(__file__).resolve().parents[1]
ASSEMBLE = runpy.run_path(str(REPO / "tools/kit/assemble.py"))
STAGE = runpy.run_path(str(REPO / "tools/kit/stage.py"))


class KitAssembly(unittest.TestCase):
    def test_pi_boot_and_growpart_agree(self):
        table = ASSEMBLE["mbr"]()
        self.assertEqual(len(table), 512)
        self.assertEqual(table[-2:], b"\x55\xaa")
        self.assertEqual(struct.unpack_from("<I", table, 440)[0], 0x93a62def)
        grow = runpy.run_path(str(REPO / "scripts/gamebird-grow-data.py"))
        expected = [(16384, 1048576, 12), (1064960, 20971520, 131),
                    (grow["START"], grow["INITIAL"], 131)]
        for n, (start, size, kind) in enumerate(expected):
            offset = 446 + n * 16
            self.assertEqual(table[offset + 4], kind)
            self.assertEqual(struct.unpack_from("<II", table, offset + 8), (start, size))
        self.assertEqual((grow["START"] + grow["INITIAL"]) * 512, ASSEMBLE["SIZE"])

    def test_no_local_preferences(self):
        with tempfile.TemporaryDirectory() as tmp:
            config = Path(tmp) / "config"
            STAGE["config"](config)
            self.assertFalse((config / "user_settings.local.json").exists())
            self.assertFalse(json.loads((config / "defaults.pi.json").read_text())["ui"]["show_diagnostics"])
            self.assertIn("bsnes_mercury_performance", (config / "systems.d/snes.json").read_text())
            self.assertNotIn("snes9x", (config / "systems.d/snes.json").read_text().lower())

    def test_control_and_scaling_profiles(self):
        def cfg(path):
            pairs = [shlex.split(line, comments=True) for line in path.read_text().splitlines()]
            return {row[0]: row[2] for row in pairs if row}

        base = REPO / "config"
        target = "/home/gamebird/gamebird-shell/config/"
        pad = cfg(base / "retroarch-autoconfig/linuxraw/GameBird Controls.cfg")
        for index, button in enumerate("a b x y l r select start up down left right".split()):
            self.assertEqual(pad[f"input_{button}_btn"], str(index))
        for system, core, aspect in (("gb", "mgba", "22"), ("gbc", "mgba", "22"), ("gba", "mgba", "22"),
                                     ("nes", "quicknes", "0"), ("genesis", "clownmdemu", "0")):
            with self.subTest(system=system):
                doc = json.loads((base / f"systems.d/{system}.json").read_text())
                args = shlex.split(doc["launch_template"])
                self.assertEqual(args[-1], "{rom_path}")
                self.assertEqual(Path(args[args.index("-L")+1]).name, core + "_libretro.so")
                chain = args[args.index("--appendconfig")+1].split("|")
                self.assertEqual(chain[0], target + "retroarch-gamebird.cfg")
                self.assertEqual(chain[-1], "/run/gamebird-retroarch-input.cfg")
                settings = cfg(base / chain[1].removeprefix(target))
                self.assertEqual(settings["joypad_autoconfig_dir"], target + "retroarch-autoconfig")
                self.assertEqual(settings["aspect_ratio_index"], aspect)
                self.assertEqual(settings["video_force_aspect"], "true")
                self.assertEqual(settings["video_scale_integer"], "false")
                self.assertEqual(settings["video_crop_overscan"], "false")
                self.assertEqual(settings["video_smooth"], "false" if system == "gba" else "true")
                options = cfg(base / settings["core_options_path"].removeprefix(target))
                if core == "mgba":
                    self.assertEqual(options["mgba_use_bios"], "OFF")
                    self.assertEqual(options["mgba_sgb_borders"], "OFF")
                elif system == "nes":
                    self.assertEqual(options["quicknes_turbo_enable"], "player 1")
                else:
                    self.assertEqual(options["clownmdemu_input_protocol"], "standard")

    def test_firmware_selection(self):
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            firmware = work / "firmware"
            (firmware / "overlays").mkdir(parents=True)
            (work / "initwork").mkdir()
            for name in ["initramfs", "initramfs7", "initramfs8"]:
                (work / "initwork" / name).write_text("new")
                (firmware / name).write_text("old")
            for name in ["config.txt", "ssh", "config.txt.bak", "cmdline.txt.before-upgrade",
                         "userconf.txt", "wpa_supplicant.conf", "overlays/test.dtbo"]:
                (firmware / name).write_text("file")
            (firmware / "cmdline.txt").write_text("console=serial0,115200 cfg80211.ieee80211_regdom=US root=PARTUUID=93a62def-02 overlayroot=tmpfs:recurse=0\n")
            out = work / "boot"
            STAGE["boot"](work, out)
            self.assertEqual({p.name for p in out.iterdir()},
                             {"cmdline.txt", "config.txt", "overlays", "initramfs", "initramfs7", "initramfs8"})
            self.assertNotIn("ieee80211_regdom", (out / "cmdline.txt").read_text())
            self.assertNotIn("serial0", (out / "cmdline.txt").read_text())
            self.assertEqual((out / "initramfs8").read_text(), "new")

    def test_private_file_filters(self):
        content = (REPO / "tools/kit/copy-os.sh").read_text()
        patterns = content.split("<<'FILTERS'\n")[1].split("\nFILTERS\n")[0]
        with tempfile.TemporaryDirectory() as tmp:
            source, target = Path(tmp) / "base", Path(tmp) / "clean"
            for name in ("home/gamebird/gamebird-shell/roms/test", "home/gamebird/.ssh/known_hosts",
                         "var/swap", "var/lib/systemd/random-seed", "var/lib/bluetooth/pair", "root/.bash_history",
                         "etc/NetworkManager/system-connections/profile", "etc/ssh/ssh_host_ed25519_key",
                         "etc/shadow", "etc/shadow.older", "etc/machine-id", "etc/ssl/private/test.key",
                         "etc/systemd/system/gbshell.service.d/90-gamebird-vm.conf",
                         "etc/systemd/system/multi-user.target.wants/smbd.service",
                         "usr/lib/arm-linux-gnueabihf/libretro/bsnes_mercury_performance_libretro.so",
                         "usr/bin/retroarch"):
                file = source / name
                file.parent.mkdir(parents=True, exist_ok=True)
                file.touch()
            subprocess.run(["rsync", "-a", "--exclude-from=-", str(source) + "/", target],
                           input=patterns + "\n", text=True, check=True)
            self.assertEqual([p.relative_to(target).as_posix() for p in target.rglob("*") if p.is_file()],
                             ["usr/bin/retroarch"])


if __name__ == "__main__":
    unittest.main()
