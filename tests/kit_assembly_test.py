"""Regression tests for the Pi's disk layout and offline staging filters."""
import hashlib
import json
import os
from pathlib import Path
import runpy
import shlex
import shutil
import struct
import subprocess
import tempfile
import unittest
from unittest.mock import patch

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

    def test_factory_console_art(self):
        # Run both halves of the real staging pipeline on a disposable payload.
        icons = STAGE["ICONS"]
        systems = "gb gbc gba nes snes genesis n64 psx".split()
        self.assertEqual(set(icons), {name + "-icon.png" for name in systems})
        self.assertEqual(len(set(icons.values())), 8)
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            arm = work / "arm"
            arm.mkdir()
            elf = bytearray(52)
            elf[:6] = b"\x7fELF\x01\x01"
            struct.pack_into("<H", elf, 18, 40)
            struct.pack_into("<I", elf, 36, 0x400)
            revision = b"1" * 40
            for name in (*STAGE["FILES"], "gamebird_psx_motion.so"):
                (arm / name).write_bytes(elf + revision)
            (work / "initwork").mkdir()
            for version in (6, 7, 8):
                (work / "initwork" / f"initrd.img-6.12.47+rpt-rpi-v{version}").touch()
            (work / "tweetrix-v2.gbv").write_bytes(b"GBV2 fixture")
            dest = work / "protected"
            with patch.object(subprocess, "check_output", return_value=revision):
                STAGE["protected"](work, arm, dest)
            root = dest / "root"
            shell = root / STAGE["SHELL"]
            motion = root / "usr/local/lib/gamebird/gamebird_psx_motion.so"
            self.assertEqual(motion.read_bytes(), elf + revision)
            self.assertEqual(motion.stat().st_mode & 0o777, 0o755)
            art = shell / "assets/system-art"
            self.assertEqual({p.name for p in art.iterdir()}, set(icons))
            self.assertEqual((shell / "assets/ui/tweetrix-v2.gbv").read_bytes(), b"GBV2 fixture")
            for name, expected in icons.items():
                file = art / name
                self.assertFalse(file.is_symlink())
                self.assertEqual(file.stat().st_mode & 0o777, 0o644)
                self.assertEqual(hashlib.sha256(file.read_bytes()).hexdigest(), expected)
                self.assertEqual(file.read_bytes(), (REPO / "assets/system-art" / name).read_bytes())
            for base, path in [(root, "etc/gamebird/kit-build.sha256"),
                               (shell / "build", "shell-payload.sha256")]:
                entries = (base / path).read_text().splitlines()
                for name, digest in icons.items():
                    self.assertIn(f"{digest}  {os.path.relpath(art / name, base)}", entries)
                subprocess.run(["sha256sum", "--quiet", "-c", path], cwd=base, check=True)

            (work / "emulator-payload/retroarch/config").mkdir(parents=True)
            image = work / "nest/image"
            (image / "data").mkdir(parents=True)
            (image / "data/fixture").write_bytes(b"fixture")
            (work / "nest/image.sha256").write_text(STAGE["manifest"](image, ["data/fixture"]))
            STAGE["writable"](work, work / "data")
            personal = work / "data/gamebird-shell/data/system-art"
            self.assertEqual(list(personal.iterdir()), [])
            (image / "data/system-art").mkdir()
            (image / "data/system-art/gb-icon.png").write_bytes(b"private")
            with self.assertRaisesRegex(ValueError, "overrides must be empty"):
                STAGE["writable"](work, work / "contaminated")

    def test_only_approved_console_art(self):
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            source = work / "art"
            source.mkdir()
            for name in STAGE["ICONS"]:
                shutil.copyfile(REPO / "assets/system-art" / name, source / name)
            for name in ("apps-icon.png", "nes-logo.png", "other-icon.png", "systemback.png"):
                (source / name).write_bytes(b"unapproved")
            STAGE["stage_console_art"](source, work / "good")
            dest = work / "good/assets/system-art"
            self.assertEqual({p.name for p in dest.iterdir()}, set(STAGE["ICONS"]))
            test = source / "nes-icon.png"
            test.unlink()
            with self.assertRaisesRegex(ValueError, "Missing or linked"):
                STAGE["stage_console_art"](source, work / "missing")
            test.symlink_to(REPO / "assets/system-art" / test.name)
            with self.assertRaisesRegex(ValueError, "Missing or linked"):
                STAGE["stage_console_art"](source, work / "linked")
            test.unlink()
            test.write_bytes((source / "snes-icon.png").read_bytes())
            with self.assertRaisesRegex(ValueError, "Unexpected console icon digest"):
                STAGE["stage_console_art"](source, work / "swapped")

    @unittest.skipUnless(shutil.which("mke2fs") and shutil.which("debugfs"), "needs e2fsprogs")
    def test_restage_console_art(self):
        # Exercise the alternate RC4 factory restaging path using only a tiny fixture.
        stage = runpy.run_path(str(REPO / "tools/kit/restage-rc5.py"))
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            root = work / "root"
            (root / STAGE["SHELL"] / "assets/boot").mkdir(parents=True)
            (root / "gamebird-shell/data").mkdir(parents=True)
            updater = root / stage["UPDATER"]
            updater.parent.mkdir(parents=True)
            updater.write_bytes(b"old updater")
            fixture = work / "fixture.ext4"
            subprocess.run(["mke2fs", "-q", "-t", "ext4", "-F", "-d", root, fixture, "8M"],
                           check=True)
            files = {path: REPO / "assets/system-art" / Path(path).name
                     for path in stage["ICON_FILES"]}
            files[stage["UPDATER"]] = REPO / "scripts/gamebird-updater.sh"
            stage["replace"](fixture, files, 0, new_files=stage["ICON_FILES"])
            stage["verify"](fixture, {**stage["ICON_FILES"],
                                     stage["UPDATER"]: stage["sha"](files[stage["UPDATER"]])})
            stage["prepare_overrides"](fixture)
            stage["prepare_overrides"](fixture)
            stage["debug"](fixture, work, ["mkdir /gamebird-shell/data/system-art/private"], True)
            with self.assertRaisesRegex(ValueError, "empty, writable"):
                stage["prepare_overrides"](fixture)

    def test_no_local_preferences(self):
        with tempfile.TemporaryDirectory() as tmp:
            config = Path(tmp) / "config"
            STAGE["config"](config)
            self.assertFalse((config / "user_settings.local.json").exists())
            self.assertFalse(json.loads((config / "defaults.pi.json").read_text())["ui"]["show_diagnostics"])
            self.assertIn("mednafen_supafaust", (config / "systems.d/snes.json").read_text())
            self.assertNotIn("snes9x", (config / "systems.d/snes.json").read_text().lower())

    def test_snes_default_and_fallback_options(self):
        def settings(path):
            lines = [shlex.split(line, comments=True) for line in path.read_text().splitlines()]
            entries = [row for row in lines if row]
            result = {key: value for key, _, value in entries}
            self.assertEqual(len(result), len(entries))
            return result

        with tempfile.TemporaryDirectory() as tmp:
            config = Path(tmp) / "config"
            STAGE["config"](config)
            doc = json.loads((config / "systems.d/snes.json").read_text())
            self.assertEqual(set(doc["rom_extensions"]), {".sfc", ".smc", ".zip", ".7z"})
            args = shlex.split(doc["launch_template"])
            self.assertEqual(args[-3:], ["-L", "/home/gamebird/.config/retroarch/cores/"
                                        "mednafen_supafaust_libretro.so", "{rom_path}"])
            prefix = "/home/gamebird/gamebird-shell/config/"
            chain = args[args.index("--appendconfig") + 1].split("|")
            self.assertEqual(chain, [prefix + "retroarch-gamebird.cfg", prefix + "retroarch-snes.cfg",
                                     "/run/gamebird-retroarch-input.cfg"])
            cfg = settings(config / "retroarch-snes.cfg")
            self.assertEqual(cfg["global_core_options"], "true")
            self.assertEqual(cfg["game_specific_options"], "false")
            self.assertEqual(cfg["audio_latency"], "64")
            self.assertEqual(cfg["audio_resampler_quality"], "0")
            self.assertEqual(cfg["core_options_path"], prefix + "retroarch-snes-options.cfg")
            self.assertEqual(settings(config / "retroarch-snes-options.cfg"),
                             settings(REPO / "tools/emulator-trial/snes/options.cfg") |
                             settings(config / "retroarch-bsnes-options.cfg"))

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
