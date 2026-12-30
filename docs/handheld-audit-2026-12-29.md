# Game Bird handheld audit · 29 December 2026

The owner plans to install games directly from Nest. This record covers one
Pi Zero 2 W with a 32-bit Raspbian 13 installation, a protected system
partition and a separate writable data partition.

## Software identity

The shell checkout was fast-forwarded to `c6fdc7d` and the OS checkout to
`e56b13e`. The handheld runs a local build of the shell including the
existing work in the checkout. Its version string identifies the base
revision. Use the binary hashes to distinguish it from upstream.

| Installed component | SHA-256 |
| --- | --- |
| gbshell | `4db2b6c83421ecbb1f156e11744cfe79e2b4f89738c70d8e59bc52b5e8c49ef4` |
| gblaunch | `3b7e01e1935f0412dbaa3445def23bd4bc843cecc0a499d6cc3dd276cb79a1ea` |
| gblibd | `179dc4e4e6df930e29ec5e67ac03b73443f6a85a4dcd85dd517ab61e10f02896` |
| gbhud | `85c48842ffda29a23942c7e468dbede650cbdfef312d28071c8b89fd6b7262c2` |
| Fast Mode core | `a4b9130f320858b3ad05dfb96ba1ac5c6f16d716a2e4a6fb4bda68eb38fd8c1f` |
| SPI presenter | `7fd2ee376e4478aa5b390f658072764d5b71a9564bb1062fa79ed76151a7b0da` |

## Library and store

Cleared three active Nest games, 50 hidden package directories, active
and hidden ROM libraries, saves, histories, game builds, artwork and cached
packages. The fresh SQLite catalog passed its integrity check with four
systems and zero games, metadata entries, assets or launch overrides.
The writable partition had about 46 GiB available after cleanup.

The live Nest catalog returned Drop Grid 1.1.0 and Hungry Hatchling 1.0.5.
Both manifests had matching versions, a positive size and a SHA-256 value.
Both package URLs answered HTTP HEAD with 200. The Plastic Platoon manifest
returned 404. No package was downloaded, installed or published.

## Emulation and menu

RetroArch loaded and unloaded each of the five core binaries without game
data. Each correctly requested content. Dry runs with synthetic headers in
a temporary catalog verified automatic selection for Extreme-G and Super
Smash Bros. on uncompressed big-endian US revision 0 images. An unknown
header used the stock core. No commercial game was used for testing.

Replaced [Snes9x](https://github.com/snes9xgit/snes9x/blob/master/LICENSE)
with the packaged ARMhf [bsnes-mercury Performance](https://docs.libretro.com/development/licenses/)
core. Removed the x86-64 higan binary and the noncommercial Pixel TFT art.
The shell draws original system icons and a background when those files are
absent. The owner's boot splash remains in place. See the
[emulator source inventory](third-party/kit-emulators.md).

## System and privacy verification

Installed the sudo update and 22 Samba-related updates. After the update
reboot the checker reported zero outstanding OS and shell updates. No units
failed. The root and firmware mounts were read-only. The writable data
partition retained the last synchronized clock value. The prior ALSA udev
error and menu audio startup warning were absent. Wi-Fi driver warnings
about registration and signal monitoring remained, but Wi-Fi, time sync,
the package repositories and Nest all worked.

Disabled guest file sharing and all Samba services. Restricted the RetroArch
HUD command port to loopback. The final check counted zero Wi-Fi profiles,
Bluetooth records, SSH host keys or content files across the checked active
and hidden paths. Cleared the shell history and old network logs. Disabled
both the SSH listener and socket on the protected root and confirmed zero
TCP listeners before the offline restart. The local login password and
machine ID remain specific to this reference installation. The final offline
screen could no longer be checked remotely.

## Checks before a production run

All 29 CTest checks and two synthetic SD image tests passed on the build
machine. The handheld's framebuffer showed the empty menu with Nest selected.
The system recognized the controller, PCM mixer and display. Test the
physical buttons, sound, battery, charging, offline boot, shutdown, HDMI,
pairing and actual game play on a separate sample.

Do not distribute a raw clone of this used card. File removal leaves
recoverable data in unallocated space and possibly swap. Build a clean
image, remove device-specific identity and default credentials, provision
unique identities per unit, and verify any alternate administrator access
on that image. Review all OS and emulator source, licenses, notices and
installation material against the final binaries before shipment.
Run the [empty-library image audit](kit-release.md) on the resulting image.

## Later SD-card check and setup build

The results above describe the earlier running handheld. The later card
checks supersede them for release readiness. Do not ship or clone this card.

The separate ARMhf setup build has SHA-256
`3320f5fe0436d663cc0f968db6177fcaca06f0ec79c55312ca12a274ce81bdda`.
It passed all 35 host CTest cases, including isolated setup, network
access, installer and image checks. No new shell or service files were
installed on the card. Live network login, ROM copying and reboot behavior
with this build remain unverified.

On the first reader connection the original shell and boot file receipts
matched. Before the installer ran, the kernel reported device read errors,
capacity dropping to zero, an aborted ext4 journal and an emergency read-only
system partition. The installer's first temporary file could not be created.
The initial unmounted read-only check also encountered I/O errors.

After reconnection the desktop mounted the system partition and replayed its
journal. The latest connection showed no new kernel I/O errors during the
checks. The unmounted filesystems still failed independent read-only checks.

| Partition | Check | Exit | Observation |
| --- | --- | --- | --- |
| Boot | `fsck.fat -n` | 1 | Reported a logical sector size of zero |
| System | `e2fsck -fn` | 4 | Invalid directory entries, checksum errors and unattached inodes |
| Data | `e2fsck -fn` | 12 | Invalid primary superblock and unusable journal. A backup superblock identified GAMEBIRD-DATA with the expected UUID |

The checks do not isolate the original cause to a reader or the card itself.
No manual filesystem repairs were applied. All partitions were left unmounted.
Preserve the original for recovery. Use a known-good build and a fresh card
for hardware acceptance. The setup package alone cannot create a bootable OS.
