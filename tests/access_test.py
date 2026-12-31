"""Test opt-in access against temporary storage and simulated service starts."""

import argparse
from contextlib import redirect_stdout
import getpass
import importlib.util
import io
import os
from pathlib import Path
import re
import runpy
import subprocess
import sys
import tempfile
import unittest
from unittest import mock


PROJECT = Path(__file__).resolve().parents[1]
if len(sys.argv) > 1 and Path(sys.argv[1]).is_dir():
    PROJECT = Path(sys.argv.pop(1)).resolve()
spec = importlib.util.spec_from_file_location("access", PROJECT / "scripts/gamebird-access.py")
access = importlib.util.module_from_spec(spec)
spec.loader.exec_module(access)
PASSWORD = b"ABCD%1234#XYZ!\n"


@unittest.skipUnless(hasattr(os, "memfd_create"), "requires Linux memfd")
class ShareClientTest(unittest.TestCase):
    def setUp(self):
        self.client = runpy.run_path(str(PROJECT / "tools/kit/check-share.py"))

    def test_reject_non_lan_and_non_address_targets(self):
        validate = self.client["private_address"]
        for value in ("localhost", "127.0.0.1", "203.0.113.15", "::1", "10.0.0.2; other"):
            with self.assertRaises(argparse.ArgumentTypeError):
                validate(value)
        for value in ("10.0.0.2", "172.16.1.9", "192.168.0.20", "169.254.9.7"):
            self.assertEqual(validate(value), value)

    def test_fresh_client_has_only_private_stdin_and_unique_test_file(self):
        names = set()
        output = io.StringIO()

        def client(args, *, cwd, stdin, capture_output, timeout):
            self.assertEqual(args[:-1], ["smbclient", "//10.0.0.2/GameBird", "--use-kerberos=off",
                                         "-A", "/dev/stdin", "-c"])
            match = re.fullmatch(r"put sample (gb-check-[0-9a-f]{32}\.txt); get \1 received; del \1",
                                 args[-1])
            self.assertIsNotNone(match)
            self.assertNotIn(match[1], names)
            names.add(match[1])
            self.assertEqual(stdin.read(), b"username = gamebird\npassword = " + PASSWORD)
            self.assertEqual(os.fstat(stdin.fileno()).st_mode & 0o777, 0o600)
            self.assertEqual(os.listdir(cwd), ["sample"])
            self.assertTrue(capture_output and timeout > 0)
            (Path(cwd) / "received").write_bytes((Path(cwd) / "sample").read_bytes())
            return subprocess.CompletedProcess(args, 0, PASSWORD, PASSWORD)

        with mock.patch.object(getpass, "getpass", return_value=PASSWORD.decode().strip()), \
             mock.patch.object(subprocess, "run", side_effect=client), redirect_stdout(output):
            for _ in range(2):
                self.client["check_share"]("smbclient", "10.0.0.2")
        self.assertEqual(len(names), 2)
        self.assertNotIn(PASSWORD.decode().strip(), output.getvalue())

    def test_fresh_client_reports_only_status_on_failure(self):
        result = subprocess.CompletedProcess([], 1, PASSWORD, b"NT_STATUS_LOGON_FAILURE")
        with mock.patch.object(getpass, "getpass", return_value=PASSWORD.decode().strip()), \
             mock.patch.object(subprocess, "run", return_value=result), \
             self.assertRaisesRegex(RuntimeError, "NT_STATUS_LOGON_FAILURE") as error:
            self.client["check_share"]("smbclient", "10.0.0.2")
        self.assertNotIn(PASSWORD.decode().strip(), str(error.exception))


class AccessTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        data = Path(temp.name)
        (data / "system").mkdir(mode=0o755)
        roms = data / "gamebird-shell/roms"
        roms.mkdir(parents=True)
        self.state = data / "system/gamebird-access"
        self.online = set()
        self.calls = []
        self.failure = None
        self.bind_shadow = True
        self.host_shadow = data / "host-shadow"
        self.host_shadow.write_bytes(b"gamebird:!:1:0:99999:7:::\n")
        changes = mock.patch.multiple(
            access, DATA=data, STATE=self.state, ROM_ROOT=roms,
            SHADOW=self.host_shadow, run=self.run_tool,
            CONFIG={"samba": PROJECT / "packaging/samba/smb.conf",
                    "ssh": PROJECT / "packaging/ssh/sshd_config"},
            TOOLS={"samba": [sys.executable], "ssh": [sys.executable]})
        changes.start()
        self.addCleanup(changes.stop)
        mount = mock.patch.object(Path, "is_mount", return_value=True)
        self.mounted = mount.start()
        self.addCleanup(mount.stop)

    def run_tool(self, command, *args, data=b"", **kwargs):
        self.calls.append((command, args, data))
        self.assertNotIn(PASSWORD.strip().decode(), str(args))
        if command == self.failure:
            raise RuntimeError("Simulated command failure")
        if command == "/usr/bin/systemctl":
            action, *units = args
            if action == "is-active":
                return b"".join(b"active\n" if u in self.online else b"inactive\n" for u in units)
            if action == "is-enabled":
                return b""
            unit, = units
            self.assertIn(unit, ("gamebird-ssh.service", "gamebird-samba.service"))
            if action == "stop":
                self.online.discard(unit)
            else:
                self.assertEqual(action, "start")
                service = unit.split("-")[1].split(".")[0]
                shadow = self.state / "ssh.enabled" if self.bind_shadow else self.host_shadow
                with mock.patch.object(access, "SHADOW", shadow):
                    access.manage(service, "prepare")
                self.online.add(unit)
                if self.failure == "startup":
                    raise RuntimeError("Simulated startup failure")
        elif command == "/usr/bin/openssl":
            self.assertEqual(args, ("passwd", "-6", "-stdin"))
            return b"$6$random$" + b"a" * 86 + b"\n"
        elif command == "/usr/bin/ssh-keygen":
            Path(args[-1]).write_bytes(b"per-device host key")
            Path(args[-1]).chmod(0o600)
        elif command == "/usr/bin/smbpasswd":
            self.assertEqual(args, ("-c", "/etc/gamebird/smb.conf", "-s", "-a", "gamebird"))
            (self.state / "samba/passdb.tdb").write_bytes(b"private passdb")
            (self.state / "samba/passdb.tdb").chmod(0o600)
        else:
            self.fail(command)
        return b""

    def status(self, service):
        output = io.StringIO()
        with redirect_stdout(output):
            access.manage(service, "status")
        return output.getvalue().strip()

    def test_first_boot_and_missing_opt_in(self):
        for service in ("ssh", "samba"):
            self.assertEqual(self.status(service), "disabled")
            with self.assertRaises(FileNotFoundError):
                access.manage(service, "prepare")
        self.assertFalse(self.state.exists())
        self.assertFalse(self.online)

    def test_password_boundaries_and_fixed_commands(self):
        for password in (PASSWORD, b"x" * 10 + b"\n", b"x" * 64 + b"\n"):
            self.assertEqual(access.read_password(io.BytesIO(password)), password)
        for password in (b"", b"short\n", b"x" * 65 + b"\n", b"missing-newline",
                         b"trailing space \n", b" spacefirst\n", b"abcde\0fghij\n"):
            with self.assertRaises(RuntimeError):
                access.read_password(io.BytesIO(password))
        for args in ([], ["ssh", "start"], ["ssh", "enable", "password"], ["other", "enable"]):
            with self.assertRaises(RuntimeError), mock.patch.object(os, "geteuid", return_value=0):
                access.main(args)
        self.assertFalse(self.calls)

    def test_ssh_key_survives_reboot_and_rotation_without_mutating_local_login(self):
        access.manage("ssh", "enable", PASSWORD)
        self.assertEqual(self.status("ssh"), "enabled")
        marker = self.state / "ssh.enabled"
        self.assertEqual(marker.stat().st_mode & 0o777, 0o600)
        self.assertEqual(self.state.stat().st_mode & 0o777, 0o700)
        self.assertNotIn(PASSWORD.strip(), marker.read_bytes())
        self.online.clear()
        self.assertEqual(self.status("ssh"), "failed")
        self.run_tool("/usr/bin/systemctl", "start", "gamebird-ssh.service")
        self.assertEqual(self.status("ssh"), "enabled")
        access.manage("ssh", "enable", b"anotherOwnerPass\n")
        self.assertEqual(sum(c.endswith("ssh-keygen") for c, _, _ in self.calls), 1)
        access.manage("ssh", "disable")
        self.assertFalse(marker.exists())
        self.assertEqual(self.status("ssh"), "disabled")
        self.assertEqual(self.host_shadow.read_bytes(), b"gamebird:!:1:0:99999:7:::\n")

    def test_samba_credentials_are_independent_and_revocable(self):
        access.manage("ssh", "enable", PASSWORD)
        access.manage("samba", "enable", PASSWORD)
        inputs = [data for command, _, data in self.calls if command.endswith("smbpasswd")]
        self.assertEqual(inputs, [PASSWORD * 2])
        self.assertEqual(self.status("samba"), "enabled")
        self.online.remove("gamebird-samba.service")
        self.run_tool("/usr/bin/systemctl", "start", "gamebird-samba.service")
        access.manage("samba", "disable")
        self.assertFalse((self.state / "samba/passdb.tdb").exists())
        self.assertEqual(self.status("ssh"), "enabled")
        self.assertEqual(self.status("samba"), "disabled")

    def test_failed_boot_can_still_be_disabled(self):
        access.manage("samba", "enable", PASSWORD)
        self.online.clear()
        (self.state / "samba/passdb.tdb").unlink()
        with self.assertRaises(FileNotFoundError):
            access.manage("samba", "prepare")
        self.assertEqual(self.status("samba"), "failed")
        access.manage("samba", "disable")
        self.assertEqual(self.status("samba"), "disabled")

    def test_no_fallback_to_host_shadow(self):
        self.bind_shadow = False
        with self.assertRaises(RuntimeError):
            access.manage("ssh", "enable", PASSWORD)
        self.assertFalse(self.online)
        self.assertEqual(self.status("ssh"), "disabled")

    def test_reject_insecure_or_malformed_credentials_at_boot(self):
        access.manage("ssh", "enable", PASSWORD)
        marker = self.state / "ssh.enabled"
        self.online.clear()
        marker.chmod(0o644)
        with self.assertRaises(RuntimeError):
            self.run_tool("/usr/bin/systemctl", "start", "gamebird-ssh.service")
        marker.chmod(0o600)
        marker.write_bytes(b"gamebird::1:0:99999:7:::\n")
        with self.assertRaises(RuntimeError):
            self.run_tool("/usr/bin/systemctl", "start", "gamebird-ssh.service")
        self.assertFalse(self.online)
        self.assertEqual(self.status("ssh"), "failed")

    def test_failed_setup_revokes_boot_consent_and_stops_listener(self):
        for service, failure in (("ssh", "/usr/bin/ssh-keygen"), ("ssh", "startup"),
                                 ("samba", "/usr/bin/smbpasswd"), ("samba", "startup")):
            self.failure = failure
            with self.assertRaises(RuntimeError):
                access.manage(service, "enable", PASSWORD)
            self.assertFalse(self.online)
            self.assertEqual(self.status(service), "disabled")

    def test_missing_or_untrusted_storage_and_stock_service_conflicts(self):
        self.online.add("ssh.socket")
        with self.assertRaises(RuntimeError):
            access.manage("ssh", "enable", PASSWORD)
        self.online.clear()
        self.mounted.return_value = False
        with self.assertRaises(RuntimeError):
            access.manage("ssh", "enable", PASSWORD)
        self.mounted.return_value = True
        self.state.symlink_to(access.ROM_ROOT)
        with self.assertRaises(RuntimeError):
            access.manage("samba", "enable", PASSWORD)
        self.assertFalse(list(access.ROM_ROOT.iterdir()))

    def test_installed_service_and_sudo_contract(self):
        package = PROJECT / "packaging"
        rules = (package / "sudoers/gamebird-access").read_text()
        self.assertNotIn("*", rules)
        grants = re.findall(r"/usr/local/lib/gamebird/gamebird-access (\w+) (\w+)", rules)
        self.assertCountEqual(grants, [(s, a) for s in ("ssh", "samba")
                                      for a in ("status", "enable", "disable")])
        for service in ("ssh", "samba"):
            unit = (package / f"systemd/gamebird-{service}.service").read_text()
            self.assertIn(f"ConditionPathExists=/data/system/gamebird-access/{service}.enabled", unit)
            self.assertIn(f"ExecStartPre=/usr/local/lib/gamebird/gamebird-access {service} prepare", unit)
            self.assertIn("/etc/gamebird/" + access.CONFIG[service].name, unit)
        ssh = (package / "systemd/gamebird-ssh.service").read_text()
        self.assertIn("BindReadOnlyPaths=/data/system/gamebird-access/ssh.enabled:/etc/shadow", ssh)
        ssh_config = access.CONFIG["ssh"].read_text()
        for setting in ("PermitRootLogin no", "PermitEmptyPasswords no", "PubkeyAuthentication no",
                        "AuthenticationMethods password", "AllowUsers gamebird@",
                        "HostKey /data/system/gamebird-access/ssh_host_ed25519_key"):
            self.assertIn(setting, ssh_config)
        samba = access.CONFIG["samba"].read_text()
        self.assertEqual(re.findall(r"(?m)^\[(.+)\]$", samba), ["global", "GameBird"])
        for setting in ("guest ok = no", "valid users = gamebird", "follow symlinks = no",
                        "path = /data/gamebird-shell/roms", "map to guest = Never",
                        "unix password sync = no", "server signing = mandatory",
                        "passdb backend = tdbsam:/data/system/gamebird-access/samba/passdb.tdb"):
            self.assertIn(setting, samba)


if __name__ == "__main__":
    unittest.main()
