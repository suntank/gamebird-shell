# Game Bird setup and network access

## Installation

The matching handheld build requires Python 3, sudo, systemd, NetworkManager,
tzdata, OpenSSL, OpenSSH Server, Samba and `smbclient`. Use the kit layout with the protected
root and a writable, root-owned `/data/system`. Install these dependencies
during image preparation and leave the stock SSH daemon, socket and Samba
services disabled. The installer leaves existing host passwords unchanged.
Remove shared administrator credentials and host identities before distribution.

The shell updater installs the helpers, sudo rules, daemon configurations and
three conditional boot units on the protected root. For a manually provisioned
image that already contains a matching shell, run the following from a trusted
checkout against the mounted system partition.

```sh
sudo python3 -I scripts/install-setup.py --root /path/to/rootfs
```

For the offline ARM update package, use only a healthy, backed-up card with a
matching Game Bird kit revision. Mount the Linux system partition labeled
`rootfs`. The package has its own executable and checksums. From the extracted
package directory, substitute the actual mount point in these commands.

```sh
sha256sum -c SHA256SUMS
root=/path/to/rootfs
sudo python3 -I scripts/install-setup.py --root "$root" --shell ./gbshell
(cd "$root" && sudo sha256sum -c etc/gamebird/setup-build.sha256)
(cd "$root/home/gamebird/gamebird-shell/build" && sha256sum -c shell-payload.sha256)
sync -f "$root"
```

Eject all partitions before removing the card. This update changes the shell,
the protected updater, service files and receipts. The base commit string is
unchanged. The new `setup-build.sha256` records the installed update separately
from the original kit build manifest. The firmware, splash, user data, ROMs,
Nest games and emulator profiles are outside this installation.

## How settings persist

Setup records a step name next to the catalog. Wi-Fi and Nest keep their own
credentials. The identity helper validates the selected name and time zone,
then saves them under `/data/system/gamebird-identity`. The boot service reapplies
them with hostnamectl and timedatectl before the shell starts.

The Samba and SSH controls each require a separate opt-in. They use
`/data/system/gamebird-access` for private state. The service units only run
when the owner has enabled that service. Enabling SSH generates a per-device
host key on first use. The SSH unit uses a private [systemd read-only bind
mount](https://manpages.debian.org/trixie/systemd/systemd.exec.5.en.html)
for its own password record. The [OpenSSH user and network limits](https://manpages.debian.org/trixie/openssh-server/sshd_config.5.en.html)
and [Samba host rules](https://www.samba.org/samba/docs/current/man-html/smb.conf.5.html)
allow private and link-local IPv4 ranges and loopback. Use a trusted network.
Only the ROM directory is exported by the Samba configuration. Anyone with
physical access to the tools can enable SSH or replace a password.

## Hardware acceptance

1. Verify offline first boot, Skip and a second boot to Home. Replay from
   Settings and confirm each optional step can be left with the D-pad and A.
2. Join Wi-Fi. Select a time zone and a device name. Reboot, check the clock
   and host name, and verify the Wi-Fi connection returns.
3. Set a Nest PIN. Reopen setup and confirm the previous PIN is still required.
   Verify the filter in Nest, including after restarting. Leave the shipping
   card free of PINs, test connections, games and saves.
4. On a separate test card, check that no SMB or SSH listener starts by default.
   Use the checks below, then verify an authenticated copy of an authorized ROM
   and rescan. Check that guest access is refused.

### Verify Network Access on a separate LAN client

Use a disposable test card and a trusted network. Never rotate a customer's
password as part of a test. Do not save credentials in logs or screenshots.

1. From **Tools → Network Access → Samba ROM share**, press **A** and then
   **X**. Confirm the user is `gamebird` and the local login check passes.
2. On a separate Linux computer with Python 3.8+ and Samba 4.15+ client
   tools, run `python3 tools/kit/check-share.py <ip>` with the displayed
   IPv4 address. Type the generated password into the hidden prompt, joining
   both lines without spaces. A new connection writes, reads, compares and
   deletes a uniquely named file in the share. Check that no test file
   remains. A local check on the device cannot verify this LAN path.
3. Finish transfers and disconnect. On the device, press **B**, **Y**,
   **X** to replace the generated password. Repeat the test in a fresh
   client process. Press **B** to hide it. Repeat with **Y**, **Y** and a manually chosen
   password, first with the D-pad and then an attached keyboard. Verify
   cancellation leaves the last working password unchanged.
4. On Windows also check the displayed UNC path in File Explorer. Close
   connections to that address before retrying. If Windows cached a prior
   login, remove just that host's entry from Windows Credential Manager and
   use a different account to enter `gamebird`. Record client error codes
   and the device's local check result, keeping secrets private.
5. Enable **SSH admin login** separately. Check its host key from a trusted
   source before signing in with `ssh gamebird@<ip>`. Confirm Samba still
   works with its own password. Reboot and repeat both checks, then disable
   Samba and confirm SSH still works. Disable SSH and check both ports are
   closed after another restart.

### Offline VM check

The VM can exercise both services through the installed helper. To include
the menu controller and rendered password checks, configure the ARM build with
`-DGBSHELL_TEST_SAMBA_VM=ON` and build the `network_access_vm` target. Supply
that separate test executable when booting the disposable VM overlay.

```sh
GAMEBIRD_SMOKE_SWITCHES=1 \
GAMEBIRD_SMOKE_NETWORK_ACCESS_TEST=/path/to/arm-build/network_access_vm \
GAMEBIRD_SMOKE_TIMEOUT=1000 \
  tools/kit/smoke-vm.sh /path/to/kit.img
```

Look for `GBSMOKE SAMBA UI PASS`. The menu check generates and replaces a
password, types a fresh one with the on-screen keyboard, signs in for each
file transfer and turns sharing off again. It uses a private IPv4 alias on
the guest's loopback adapter. Physical buttons, a separate computer, client
credential caching and Wi-Fi still require the hardware checks above.
