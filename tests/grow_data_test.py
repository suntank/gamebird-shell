"""Simulate two boots and interrupted expansion. Never access a block device."""

import importlib.util
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from unittest import mock


ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("grow", ROOT / "scripts/gamebird-grow-data.py")
grow = importlib.util.module_from_spec(spec)
spec.loader.exec_module(grow)
HOOK = ROOT / "packaging/initramfs/gamebird-machine-id"
ID = b"1234567890abcdef1234567890abcdef\n"


class FirstBoot(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name)
        self.block = self.root / "mmcblk0"
        self.data = self.root / "data"
        self.system = self.data / "system"
        self.current = self.root / "etc/machine-id"
        self.saved = self.system / "machine-id"
        self.done = self.system / "gamebird-data-grown"
        self.data.mkdir(mode=0o755)
        self.system.mkdir(mode=0o755)
        self.current.parent.mkdir()
        self.current.write_bytes(ID)
        machine = self.root / "model"
        machine.write_bytes(b"Raspberry Pi Zero 2 W\x00")
        (self.block / "device").mkdir(parents=True)
        (self.block / "device/type").write_text("SD\n")
        (self.block / "ro").write_text("0\n")
        (self.block / "size").write_text("122191872\n")
        parts = []
        for n, (start, size, kind) in enumerate(
                [(16384, 1048576, "c"), (1064960, 20971520, "83"), (22036480, 7323648, "83")], 1):
            directory = self.block / f"mmcblk0p{n}"
            directory.mkdir()
            (directory / "start").write_text(str(start))
            (directory / "size").write_text(str(size))
            parts.append({"node": f"/dev/mmcblk0p{n}", "start": start, "size": size, "type": kind})
        self.table = {"label": "dos", "unit": "sectors", "sectorsize": 512, "partitions": parts}
        self.fs = grow.INITIAL
        self.writes = []
        self.uuid = grow.UUID
        self.refresh = True
        self.resize = True
        patch = mock.patch.multiple(grow, DATA=self.data, BLOCK=self.block, MACHINE_ID=self.current,
                                    MODEL=machine, NO_GROW=self.root / "no-grow-data",
                                    check_device=mock.Mock(), run=self.run_command)
        patch.start()
        self.addCleanup(patch.stop)

    def run_command(self, *args):
        if args == ("/usr/sbin/blkid", "-p", "-o", "export", "/dev/mmcblk0p3"):
            return f"TYPE=ext4\nLABEL=GAMEBIRD-DATA\nUUID={self.uuid}\n"
        if args == ("/usr/sbin/sfdisk", "--json", "/dev/mmcblk0"):
            return json.dumps({"partitiontable": self.table})
        if args == ("/usr/sbin/tune2fs", "-l", "/dev/mmcblk0p3"):
            return f"Block count: {self.fs // 8}\nBlock size: 4096\n"
        if args == ("/usr/bin/growpart", "--update", "on", "/dev/mmcblk0", "3"):
            self.writes.append("partition")
            length = int((self.block / "size").read_text()) - grow.START - 33
            self.table["partitions"][2]["size"] = length
            if self.refresh:
                (self.block / "mmcblk0p3/size").write_text(str(length))
            return ""
        if args == ("/usr/sbin/resize2fs", "/dev/mmcblk0p3"):
            self.writes.append("ext4")
            if self.resize:
                self.fs = self.table["partitions"][2]["size"]
            return ""
        self.fail(f"Unexpected command {args!r}")

    def test_fresh_card_and_second_boot(self):
        grow.main()
        self.assertEqual(self.writes, ["partition", "ext4"])
        self.assertEqual(self.saved.read_bytes(), ID)
        self.assertEqual(self.saved.stat().st_mode & 0o777, 0o600)
        self.assertTrue(self.done.is_file())
        self.current.write_bytes(b"")
        self.restore()
        self.assertEqual(self.current.read_bytes(), ID)
        grow.main()
        self.assertEqual(self.writes, ["partition", "ext4"])

    def test_no_expansion_still_provisions_id(self):
        grow.NO_GROW.touch()
        grow.main()
        self.assertEqual(self.saved.read_bytes(), ID)
        self.assertFalse(self.done.exists())
        grow.NO_GROW.unlink()
        (self.block / "size").write_text(str(grow.START + grow.INITIAL))
        grow.main()
        self.assertEqual(self.writes, [])
        self.assertTrue(self.done.is_file())

    def test_resume_after_kernel_refresh_failure(self):
        self.refresh = False
        with self.assertRaisesRegex(RuntimeError, "stale kernel"):
            grow.main()
        self.assertFalse(self.done.exists())
        self.assertEqual(self.writes, ["partition"])
        (self.block / "mmcblk0p3/size").write_text(str(self.table["partitions"][2]["size"]))
        self.resize = False
        with self.assertRaisesRegex(RuntimeError, "Filesystem expansion"):
            grow.main()
        self.assertFalse(self.done.exists())
        self.resize = True
        grow.main()
        self.assertTrue(self.done.exists())
        self.assertEqual(self.writes, ["partition", "ext4", "ext4"])

    def test_unexpected_layout_or_hardware_prevents_changes(self):
        self.uuid = "other"
        with self.assertRaises(RuntimeError):
            grow.main()
        self.assertFalse(self.saved.exists())
        self.uuid = grow.UUID
        for path, value in ((grow.MODEL, "Other board"), (self.block / "device/type", "MMC"),
                            (self.block / "ro", "1"), (self.block / "size", "10000"),
                            (self.block / "mmcblk0p2/size", "10000"),
                            (self.block / "mmcblk0p3/start", "10000")):
            original = path.read_bytes()
            path.write_text(value)
            with self.subTest(path=path), self.assertRaises(RuntimeError):
                grow.main()
            path.write_bytes(original)
        self.table["partitions"].append({})
        with self.assertRaises(RuntimeError):
            grow.main()
        self.assertFalse(self.done.exists())
        self.assertEqual(self.writes, [])

    def test_preserve_id_on_restore_failure(self):
        self.saved.write_bytes(ID)
        self.saved.chmod(0o600)
        self.current.write_bytes(b"a" * 32 + b"\n")
        with self.assertRaisesRegex(RuntimeError, "restore failed"):
            grow.main()
        self.assertEqual(self.saved.read_bytes(), ID)
        self.assertEqual(self.writes, [])

    def restore(self):
        # The isolated PATH lacks any disk utilities. Shell stubs expose the
        # existing fixture directory instead of invoking mount or umount.
        tools = self.root / "bin"
        if not tools.exists():
            tools.mkdir()
            for tool in ("stat", "grep", "cat"):
                (tools / tool).symlink_to(shutil.which(tool))
        stubs = r"""
findmnt() { echo overlay; }
blkid() { echo "$UUID"; }
mkdir() { :; }
rmdir() { :; }
mount() { test "$*" = "-t ext4 -o ro,nodev,nosuid,noexec $fixture $fixture"; }
umount() { test "$1" = "$fixture"; }
stat() { v=$(command stat "$@"); echo "0:${v#*:}"; }
"""
        script = HOOK.read_text().replace("device=/dev/mmcblk0p3", 'device="$fixture"')
        script = script.replace("work=/run/gamebird-identity", 'work="$fixture"').replace("[ -b ", "[ -d ")
        subprocess.run(["/bin/sh", "-c", stubs + script], check=True,
                       env={"PATH": str(tools), "UUID": self.uuid,
                            "fixture": str(self.data), "rootmnt": str(self.root)})

    def test_blank_card_and_malformed_ids(self):
        self.current.write_bytes(b"")
        self.restore()
        self.assertEqual(self.current.read_bytes(), b"")
        for invalid in (b"0" * 32 + b"\n", b"z" * 32 + b"\n", b"garbage\n"):
            self.saved.write_bytes(invalid)
            self.saved.chmod(0o600)
            self.restore()
            self.assertEqual(self.current.read_bytes(), b"")
        self.saved.write_bytes(ID)
        self.uuid = "other"
        self.restore()
        self.assertEqual(self.current.read_bytes(), b"")


if __name__ == "__main__":
    unittest.main()
