"""Exercise the real service installation in a disposable root tree."""

import hashlib
from pathlib import Path
import runpy
import shutil
import subprocess
import tempfile
import unittest

INSTALL = runpy.run_path(str(Path(__file__).resolve().parents[1] / "scripts/install-setup.py"))


@unittest.skipUnless(shutil.which("systemctl") and Path("/usr/sbin/visudo").exists(),
                     "requires systemctl and visudo")
class InstallSetup(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name) / "root"
        self.build = self.root / INSTALL["SHELL"] / "build"
        self.build.mkdir(parents=True)
        self.units = self.root / "etc/systemd/system"
        self.units.mkdir(parents=True)
        (self.root / "etc/gamebird").mkdir()
        (self.root / "etc/gamebird/kit").touch()
        (self.root / "usr/lib/systemd/system").mkdir(parents=True)
        (self.root / "usr/lib/systemd/system/multi-user.target").write_text("[Unit]\nDescription=Test\n")
        for path in ("usr/sbin/sshd", "usr/sbin/smbd", "usr/bin/smbpasswd", "usr/bin/openssl",
                     "usr/bin/ssh-keygen", "usr/bin/hostnamectl", "usr/bin/timedatectl",
                     "usr/share/zoneinfo/zone.tab"):
            item = self.root / path
            item.parent.mkdir(parents=True, exist_ok=True)
            item.touch()
        commit = b"a" * 40
        (self.build / "shell-commit").write_bytes(commit + b"\n")
        (self.build / "gbshell").write_bytes(b"old")
        self.old = hashlib.sha256(b"old").hexdigest()
        (self.build / "shell-payload.sha256").write_text(f"{self.old}  gbshell\n")
        self.binary = Path(directory.name) / "shell"
        self.binary.write_bytes(b"\x7fELF\x01\x01" + bytes(12) + b"\x28\x00" + commit)

    def test_install_and_repeat(self):
        for _ in range(2):
            INSTALL["install"](self.root, self.binary)
            for unit in INSTALL["UNITS"]:
                link = self.units / "multi-user.target.wants" / unit
                self.assertTrue(link.is_symlink())
            for path in ("etc/gamebird/setup-build.sha256",):
                subprocess.run(["sha256sum", "--check", path], cwd=self.root, check=True)
            subprocess.run(["sha256sum", "--check", "shell-payload.sha256"], cwd=self.build, check=True)
            self.assertFalse((self.root / "data").exists())
            self.assertEqual((self.build / "gbshell").read_bytes(), self.binary.read_bytes())

    def test_refuse_mismatched_shell_or_existing_listener(self):
        wants = self.units / "multi-user.target.wants"
        wants.mkdir()
        stock = wants / "ssh.service"
        stock.symlink_to("../ssh.service")
        with self.assertRaisesRegex(ValueError, "Disable"):
            INSTALL["install"](self.root, self.binary)
        stock.unlink()
        self.binary.write_bytes(b"not an ARM program")
        with self.assertRaisesRegex(ValueError, "32-bit ARM"):
            INSTALL["install"](self.root, self.binary)
        self.assertEqual((self.build / "gbshell").read_bytes(), b"old")

    def test_reject_symlink_in_privileged_destination(self):
        (self.root / "etc/sudoers.d").symlink_to(self.root.parent)
        with self.assertRaisesRegex(ValueError, "symlink"):
            INSTALL["install"](self.root)
        self.assertFalse((self.root.parent / "gamebird-access").exists())


if __name__ == "__main__":
    unittest.main()
