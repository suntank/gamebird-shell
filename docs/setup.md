# Game Bird setup and network access

## Installation

The matching handheld build requires Python 3, sudo, systemd, NetworkManager,
tzdata, OpenSSL, OpenSSH Server and Samba. Use the kit layout with the protected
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
   Enable Samba, test an authenticated ROM copy and rescan, then check guest
   access is refused. Verify password replacement and reboot persistence.
5. Enable SSH separately, verify the displayed login works and the old Linux
   password fails. Disable each service and check the ports after restarting.
   Confirm that changing one service leaves the other available.
