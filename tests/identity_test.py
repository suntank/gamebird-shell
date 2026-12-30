"""Exercise first-run identity changes with disposable /etc, /data and fake systemd."""

import importlib.util
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock


ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("identity", ROOT / "scripts/gamebird-identity.py")
identity = importlib.util.module_from_spec(spec)
spec.loader.exec_module(identity)


class IdentityTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        self.data = root / "data"
        self.etc = root / "etc"
        self.state = self.data / "system/gamebird-identity"
        self.zones = root / "zoneinfo"
        self.data.mkdir(mode=0o755)
        self.state.parent.mkdir(mode=0o755)
        self.etc.mkdir()
        for name in ("Etc/UTC", "America/Argentina/Buenos_Aires", "Etc/GMT+4"):
            zone = self.zones / name
            zone.parent.mkdir(parents=True, exist_ok=True)
            zone.write_bytes(b"TZif2")
        (self.zones / "UTC").symlink_to("Etc/UTC")
        (self.zones / "iso3166.tab").write_text("# ZZ is not a country\nUS\tUnited States\nCI\tCôte d'Ivoire\n")
        self.hosts = self.etc / "hosts"
        self.hosts.write_text("127.0.0.1 localhost\n127.0.1.1\tpi alias # comment\n::1 localhost\n")
        self.run = mock.Mock()
        for patch in (mock.patch.multiple(identity, DATA=self.data, ETC=self.etc, ZONES=self.zones),
                      mock.patch.object(Path, "is_mount", return_value=True),
                      mock.patch.object(identity.subprocess, "run", self.run)):
            patch.start()
            self.addCleanup(patch.stop)

    def commands(self):
        return [call.args[0] for call in self.run.call_args_list]

    def test_apply_and_restore_after_overlay_reset(self):
        identity.main(["restore"])
        self.assertFalse(self.state.exists())
        self.run.assert_not_called()
        identity.main(["hostname", "BirD-7"])
        identity.main(["timezone", "America/Argentina/Buenos_Aires"])
        self.assertEqual((self.state / "hostname").read_text(), "bird-7\n")
        self.assertEqual((self.state / "timezone").read_text(), "America/Argentina/Buenos_Aires\n")
        self.assertEqual(self.state.stat().st_mode & 0o777, 0o700)
        self.assertEqual((self.state / "hostname").stat().st_mode & 0o777, 0o600)
        self.assertEqual(self.hosts.read_text(), "127.0.0.1 localhost\n127.0.1.1\tbird-7 alias # comment\n::1 localhost\n")
        commands = [["/usr/bin/hostnamectl", "--no-ask-password", "hostname", "bird-7"],
                    ["/usr/bin/timedatectl", "--no-ask-password", "set-timezone", "America/Argentina/Buenos_Aires"]]
        self.assertEqual(self.commands(), commands)
        self.assertFalse((self.etc / "timezone").exists())
        self.hosts.write_text("127.0.0.1 localhost\n")
        self.run.reset_mock()
        identity.main(["restore"])
        self.assertEqual(self.commands(), commands)
        self.assertEqual(self.hosts.read_text(), "127.0.0.1 localhost\n127.0.1.1\tbird-7\n")

    def test_single_setting_and_legacy_timezone(self):
        timezone = self.etc / "timezone"
        timezone.write_text("Etc/UTC\n")
        identity.main(["timezone", "Etc/GMT+4"])
        self.assertEqual(timezone.read_text(), "Etc/GMT+4\n")
        identity.main(["timezone", "UTC"])
        self.assertEqual(timezone.read_text(), "UTC\n")
        self.run.reset_mock()
        identity.main(["restore"])
        self.assertEqual(self.commands(), [["/usr/bin/timedatectl", "--no-ask-password", "set-timezone", "UTC"]])

    def test_wifi_country_and_restore_preserve_radio_and_timezone(self):
        timezone = self.etc / "timezone"
        timezone.write_text("Etc/UTC\n")
        identity.main(["country", "CI"])
        self.assertEqual((self.state / "country").read_text(), "CI\n")
        self.assertEqual(self.commands(), [["/usr/sbin/iw", "reg", "set", "CI"],
                                           ["/usr/sbin/rfkill", "unblock", "wifi"]])
        self.run.reset_mock()
        identity.main(["restore"])
        self.assertEqual(self.commands(), [["/usr/sbin/modprobe", "cfg80211"],
                                           ["/usr/sbin/iw", "reg", "set", "CI"]])
        self.assertEqual(timezone.read_text(), "Etc/UTC\n")

    def test_wifi_country_error_keeps_saved_choice(self):
        identity.main(["country", "US"])
        self.run.reset_mock()
        self.run.side_effect = subprocess.CalledProcessError(1, "iw")
        with self.assertRaises(subprocess.CalledProcessError):
            identity.main(["country", "CI"])
        self.assertEqual(self.commands(), [["/usr/sbin/iw", "reg", "set", "CI"]])
        self.assertEqual((self.state / "country").read_text(), "US\n")

    def test_invalid_inputs_rejected_before_any_change(self):
        (self.zones / "fake").write_text("not a zone")
        outside = self.etc / "outside"
        outside.write_bytes(b"TZif")
        (self.zones / "link").symlink_to(outside)
        for args in ([], ["restore", "extra"], ["set-time", "now"], ["hostname", "ok", "extra"]):
            with self.assertRaises(ValueError):
                identity.main(args)
        for name in ("", "-x", "x-", "a" * 64, "a.b", "My Bird", "x\n", "é", "$(x)", "LOCALHOST"):
            with self.subTest(name=name), self.assertRaises(ValueError):
                identity.main(["hostname", name])
        for zone in ("", "--help", "UTC\n", "Etc//UTC", "../UTC", "/UTC", "fake", "link", "Etc/Unknown"):
            with self.subTest(zone=zone), self.assertRaises(ValueError):
                identity.main(["timezone", zone])
        for country in ("", "us", "Us", "US\n", "ZZ", "00", "USA", "US --help", "UÉ"):
            with self.subTest(country=country), self.assertRaises(ValueError):
                identity.main(["country", country])
        self.assertFalse(self.state.exists())
        self.run.assert_not_called()

    def test_no_fallback_to_volatile_or_unsafe_storage(self):
        with mock.patch.object(Path, "is_mount", return_value=False), self.assertRaises(OSError):
            identity.main(["hostname", "bird"])
        self.data.chmod(0o777)
        with self.assertRaises(PermissionError):
            identity.main(["timezone", "UTC"])
        self.data.chmod(0o755)
        self.state.symlink_to(self.etc)
        with self.assertRaises(PermissionError):
            identity.main(["hostname", "bird"])
        self.assertFalse((self.etc / "hostname").exists())
        self.run.assert_not_called()

    def test_systemd_failure_keeps_previous_setting(self):
        identity.main(["hostname", "old"])
        previous = self.hosts.read_text()
        self.run.side_effect = subprocess.CalledProcessError(1, "hostnamectl")
        with self.assertRaises(subprocess.CalledProcessError):
            identity.main(["hostname", "new"])
        self.assertEqual((self.state / "hostname").read_text(), "old\n")
        self.assertEqual(self.hosts.read_text(), previous)
        self.assertEqual(list(self.state.iterdir()), [self.state / "hostname"])
        self.assertEqual(list(self.etc.iterdir()), [self.hosts])

    def test_corrupt_boot_setting_does_not_block_other_setting(self):
        self.state.mkdir(mode=0o700)
        (self.state / "hostname").write_text("invalid\nhostname")
        (self.state / "timezone").write_text("UTC\n")
        with self.assertRaisesRegex(ValueError, "hostname"):
            identity.main(["restore"])
        self.assertEqual(self.commands(), [["/usr/bin/timedatectl", "--no-ask-password", "set-timezone", "UTC"]])


if __name__ == "__main__":
    unittest.main()
