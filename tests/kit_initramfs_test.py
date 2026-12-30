"""Offline tests for the Pi firmware archive editor."""

import importlib.util
from pathlib import Path
import shutil
import subprocess
import unittest


PROJECT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("initrd", PROJECT / "scripts/prepare-kit-initramfs.py")
initrd = importlib.util.module_from_spec(spec)
spec.loader.exec_module(initrd)


def member(content=b"fixture", inode=1, links=1):
    return [inode, 0o100755, 0, 0, links, 1234, 0, 0, 0, 0, 0, 0, 0], content


@unittest.skipUnless(shutil.which("zstd"), "requires Zstandard")
class KitInitramfs(unittest.TestCase):
    def setUp(self):
        self.renderer = b"\x7fELF\x01\x01" + bytes(12) + b"\x28\x00" + bytes(16) + b"\x00\x04\x00\x00"
        self.early = initrd.encode({
            "usr/lib/modules/6.12.47+rpt-rpi-v8/panel-mipi-dbi.ko.xz": member(),
            "usr/lib/modules/6.12.47+rpt-rpi-v8/spi-bcm2835.ko.xz": member(),
            "usr/lib/modules/6.12.47+rpt-rpi-v8/overlay.ko.xz": member(),
            initrd.END: member(b""),
        })
        self.main = {path: member() for path in (
            initrd.SPLASH, initrd.IMAGE, initrd.BINARY, "usr/local/lib/gamebird/gbsplash-timeout",
            "usr/lib/firmware/panel.bin", "etc/gamebird/boot-splash.conf",
            "scripts/init-bottom/overlayroot", "usr/bin/findmnt", "usr/sbin/blkid", ".random-seed")}
        self.main.update({
            "scripts/init-top/ORDER": member(b'/scripts/init-top/00-gamebird-splash "$@"\n'),
            initrd.ORDER: member(b'/scripts/init-bottom/overlayroot "$@"\n/scripts/init-bottom/udev "$@"\n'),
            "usr/bin/mount": member(b"", 99, 2),
            "usr/bin/umount": member(b"busybox", 99, 2),
        })

    def source(self):
        archive = initrd.encode({**self.main, initrd.END: member(b"")})
        return self.early + subprocess.check_output(["zstd", "-qc"], input=archive)

    def test_repeatable_edit_preserves_early_archive_and_busybox(self):
        kernel, output = initrd.prepare(self.source(), self.renderer, "v8")
        self.assertEqual(kernel, "6.12.47+rpt-rpi-v8")
        early, _, files = initrd.unpack(output)
        self.assertEqual(early, self.early)
        self.assertNotIn(".random-seed", files)
        self.assertEqual(files[initrd.BINARY][1], self.renderer)
        self.assertEqual(files["usr/bin/mount"][0][0], files["usr/bin/umount"][0][0])
        self.assertEqual(files["usr/bin/umount"][1], b"busybox")
        order = files[initrd.ORDER][1]
        self.assertLess(order.index(b"overlayroot"), order.index(b"gamebird-machine-id"))
        self.assertLess(order.index(b"gamebird-machine-id"), order.index(b"udev"))
        self.assertEqual(initrd.prepare(output, self.renderer, "v8")[1], output)

    def test_reject_wrong_kernel_and_sensitive_data(self):
        with self.assertRaisesRegex(ValueError, "flavor"):
            initrd.prepare(self.source(), self.renderer, "v7")
        for name in ("etc/ssh/ssh_host_ed25519_key", "etc/machine-id", "etc/NetworkManager/system-connections/test"):
            self.main[name] = member()
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, "Personal data"):
                initrd.prepare(self.source(), self.renderer, "v8")
            del self.main[name]
        self.main["etc/misc"] = member(b"-----BEGIN OPENSSH PRIVATE KEY-----")
        with self.assertRaisesRegex(ValueError, "Private key material"):
            initrd.prepare(self.source(), self.renderer, "v8")


if __name__ == "__main__":
    unittest.main()
