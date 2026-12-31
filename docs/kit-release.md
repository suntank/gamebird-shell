# Game Bird DIY kit release

Build the master on freshly formatted filesystems. A raw clone of a used card
can expose deleted games, passwords and saves in free space or swap. Keep any
reference card private. The December 11 VM image failed its audit.

## First boot and the Nest library

The kit opens [first-time setup](setup.md). Keep `setup-v1`, the saved
machine ID and the data expansion marker absent. Leave Wi-Fi profiles,
Bluetooth pairings, parental PINs, SSH keys and network credentials off the
master. Enable the conditional Game Bird access units without their opt-in
markers. Disable the stock Samba and SSH services and the SSH socket.

The preloaded kit uses three official Nest packages. Install them into an
empty staging directory using the native Nest service. Fetch the live
catalog and manifests, check version agreement and let the installer verify
each archive's size and SHA-256 before extraction.

| Game | Nest slug | Release on 29 December 2026 |
| --- | --- | --- |
| Drop Grid | `drop-grid` | 1.1.0 |
| Hungry Hatchling | `hungry-hatchling` | 1.0.5 |
| Plastic Platoon Demo | `plastic-platoon-demo` | 0.1.0 |

Copy the library records and icons into `/data/gamebird-shell/apps`.
Copy the versioned install registry, package directories, manifests, catalog
and artwork cache into `/data/gamebird-shell/data/nest`. All launcher and
registry paths must refer to `/home/gamebird/gamebird-shell` on the console.
Keep the supplied copyright notices and sources with the games. Preserve
the demo's official mission archives, including names ending in
`-test.pk3`, and Hungry Hatchling's packaged `game_unlocks.json` defaults.
Verify those files against the clean staging checksums. Keep all runtime
saves, logs, personal settings and play history empty. The shell can
populate its SQLite catalog at first boot.

For an empty variant, omit all Nest payloads, registry entries and cached
artwork. Both variants need writable `apps`, ROM and Nest directories.
Keep the ROM tree empty on the data partition and underneath all mounts
on the protected root. Provide empty folders for `gb`, `gbc`, `gba`, `nes`, `genesis`, `snes`,
`psx/bios` and `n64` under `roms`. Only GAMEBIRD should appear on a fresh
kit with Nest preloads. Test the first and last game in each folder and
the hidden-game visibility setting. Follow the [cartridge guide](third-party/cartridge-cores.md)
for the added cores and matching source archive.

* Include the owner's splash and embedded Tweetrix. Verify the eight
  [approved console illustrations](../assets/system-art/SOURCE.md) against
  `tools/kit/console_art.py` in the protected shell's `assets/system-art`.
  Keep the personal `data/system-art` directory empty. Exclude Pixel TFT
  icons, logos and wallpaper, including `systemback.rgb565`, from all
  shipping files, source archives and update payloads.
* Use the Game Bird ARMhf bsnes-mercury Performance build for SNES. Its
  source uses a free SPC700 startup implementation and excludes the
  original profile ROMs. Check the stock
  Mupen64Plus, Mupen64Plus-Next and PCSX-ReARMed binaries and both
  [N64 profile files](../tools/n64/README.md) on the writable partition.
  Keep the [corresponding source, notices and build scripts](third-party/kit-emulators.md) available
  to owners without requiring SSH or Samba.
* On kit hardware, `/etc/gamebird/kit` marks an installation that requires
  a compatible update installer. The updater removes the theme before
  installing and rejects older shell installers. Deploy the kit-aware updater
  together with the shell. Restrict UDP 55355 to loopback with
  `packaging/gamebird-hud.nft` so the battery monitor still works.
* Run the checks before booting the master. Use a separate sample to test
  installation, upgrades and persistence.

## Check an offline image

Run from the shell checkout on Linux with Python 3, sfdisk, e2image and debugfs. Use a trusted raw file and a private scratch filesystem with room for the allocated root and data blocks. No root privileges or mounts are needed.

The default check expects the three preloads. For a release build, create a
trusted external checksum list from the validated staging directory after
setting the final device paths. Use an independent copy of that list when
checking the image.

```sh
(cd /path/to/staged-library && find apps data/nest -type f -print0 | sort -z | xargs -0 sha256sum) > nest.sha256
python3 tools/check-kit-image.py /path/to/master.img --scratch build --nest-checksums nest.sha256
```

For an empty library, use the alternative check.

```sh
python3 tools/check-kit-image.py /path/to/empty.img --scratch build --empty-library
```

The script checks partition geometry, the GAMEBIRD-DATA label, Nest
metadata and paths, ARMhf emulator files and build records, selected
personal data locations and network services. A finding or incomplete scan
returns a nonzero exit code. The internal build records detect mismatched
files. Keep independent checksums for the entire image. The tool cannot
prove redistribution rights, detect all personal data, inspect deleted
sectors or validate gameplay.

## Before freezing the master

1. Record the exact shell revision, local changes and binary hashes. Exclude local test files, logs, backups, development workspaces and saves. If preloading games, record package hashes, confirm platform compatibility and verify distribution rights for every package and asset.
2. Review emulator and OS licenses, required notices and corresponding source. Verify each enabled core in its runtime location after the data partition is mounted. Inspect the hidden lower directories too. Exclude Snes9x absent commercial permission. Remove third-party ROMs and proprietary BIOS files from all layers and backups.
3. Build from clean filesystems to avoid copying deleted data. Check the boot partition, root and data for credentials, shell history, access tokens, pairing records, Wi-Fi profiles, logs, personal saves and caches. Disable unneeded remote access. Verify unique identities on separate cards and persistence after reboot with the overlay enabled. Never ship shared administrative credentials or private host keys.
4. Test the smallest physical card in the lot against the raw image length. A nominal capacity alone does not establish fit. Verify the written bytes against the master **before** the first boot.
5. Cold boot offline on real Game Bird hardware. Verify the initial library and menu. Check charging and battery indication, sound, volume, controls, screen and shutdown. On a separate sample, test Wi-Fi, Nest installation, updates and enabled emulators with authorized test content. Play, save, quit to Shell, reboot and confirm saves survive. Never recapture that test card for shipping.
6. Freeze the untouched, tested image with a release ID, physical test results and checksum. Reverify every flash. Use the same frozen image for subsequent orders.

```sh
sha256sum gamebird-kit.img > gamebird-kit.img.sha256
sha256sum -c gamebird-kit.img.sha256
```

## December 11 reference findings

The active library has all three entries. The root layer contains a .smc file under the ROM mount, Bluetooth state, Snes9x, a machine ID and SSH host keys. SSH and Samba are enabled. All three RetroArch core paths are missing under the active data mount. Plastic Platoon contains test packs and a mission log. The image records shell commit a3613a0, older than the local December work. Repeat the audit on the replacement image.
