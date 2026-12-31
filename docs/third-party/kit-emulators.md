# Emulator sources on the Game Bird kit

The data partition contains `gamebird-shell/licenses` and
`gamebird-shell/third-party-source`. Mount the data partition on Linux to
read them. The kit does not need an active network share.

| Component | Source and build material |
| --- | --- |
| RetroArch | `third-party-source/retroarch-bsnes` contains the source package description, original and Debian archives, checksums, notices and the GPLv3 text. Extract with `dpkg-source -x retroarch_1.20.0+dfsg-2.dsc` and see `debian/rules`. |
| Beetle Supafaust | `third-party-source/supafaust` contains the exact upstream source, GPL text, checksums and ARMhf build script for the default SNES core. |
| bsnes-mercury Performance | `third-party-source/bsnes-mercury` contains the cleaned source with StackBlender's free SPC700 startup implementation, the copier-header patch, build script and license notices. Use the build instructions below for the patched fallback. |
| Mupen64Plus | See [the stock build record](lr-Mupen64Plus.md) and `licenses/lr-mupen64plus`. |
| Mupen64Plus Fast Mode | Use the stock upstream archive and `licenses/GameBird-Fast-Mode`. See `CHANGES.txt` for the release patches, build commands and independent SPI display helper. |
| Mupen64Plus-Next | See [the Next build record](Mupen64Plus-Next.md) and `licenses/Mupen64Plus-Next`. |
| PCSX-ReARMed | See [the ARM build record](pcsx-rearmed.md), `licenses/build-pcsx-rearmed.sh` and `third-party-source/pcsx-rearmed-2e3c103.tar.gz` with submodules. |

For mGBA, QuickNES and ClownMDEmu, see the [cartridge source and installation guide](cartridge-cores.md).
The three added core binaries, corresponding source and notices are also
included in the RC1 offline update.

The writable partition holds the cartridge, Supafaust, Mupen64Plus and PCSX binaries in
`retroarch/config/cores`. Replacements must match the ARMhf architecture,
RetroArch ABI and paths in `gamebird-shell/config/systems.d`. The packaged
bsnes fallback and RetroArch executable reside in the protected root.
The Game Bird bsnes build omits the profile ROMs and replaces the embedded
sound processor startup program. Installing the stock package can restore
the original firmware. Test audio and timing whenever replacing this core.

Keep the console powered off while the card is mounted on another computer.
Unmount both filesystems before returning the card to the console.

To verify the nine ARMhf files on the writable partition, run
`sha256sum -c gamebird-shell/licenses/core-binaries.sha256` from the root of
that partition. For the bsnes fallback run
`sha256sum -c /data/gamebird-shell/licenses/protected-cores.sha256` from
the root of the protected partition with the data partition mounted at
`/data`. The release maintainer should check source and binary versions
after OS updates. Verify source completeness, including any distribution-specific
patches and dependencies, for the entire shipping image. Include the notices,
source and applicable build and installation information for recipients under
the terms of [GPLv2](https://opensource.org/license/gpl-2.0) and
[GPLv3](https://raw.githubusercontent.com/libretro/RetroArch/master/COPYING).

## SNES core selection and source

The default is [Beetle Supafaust](https://docs.libretro.com/library/mednafen_supafaust/)
1.29.0 from [commit 642d1d1](https://github.com/libretro/supafaust/tree/642d1d1b6684aa7e306a02a89885f3f5456a5157).
The unmodified Mednafen code is licensed under GPL-2.0-or-later.
The archive includes individual author notices, including the permissive
libretro interface header. The ARMhf build uses the Cortex-A53 target,
RGB565 output and simulated SPC700 startup. No additional BIOS is needed.
Keep one cartridge per ZIP or 7z archive. Plain SFC and SMC files work too.

For a game that needs a chip such as OBC1 or SPC7110, choose **Launch options**
and select `bsnes_mercury_performance_libretro.so` for that game.
Use the original core to resume its save states. Back up in-game saves before
switching cores. Save directories and state formats can differ.
The GPL-3.0-or-later Game Bird bsnes patch dated 31 December 2026 corrects
512-byte copier-header detection on files aligned to 32 KiB banks. See
`BSNES.md`, `GAMEBIRD.txt`, `bsnes-LICENSE` and `bsnes-gamebird.copyright`
beside the cleaned source. The archive preserves the SPC700 license.

Copy both source folders from `gamebird-shell/third-party-source` to a
Linux workstation. Install GNU Make, patch, tar, gzip, xz, Python 3,
ARMhf development headers, cross GCC/G++ and binutils. The reference
toolchain used GCC 13.3.0. From the directory containing those two folders run

```sh
(cd supafaust && sha256sum -c SHA256SUMS && sh build-supafaust.sh supafaust-642d1d1.tar.gz arm-build)
(cd bsnes-mercury && sha256sum -c SHA256SUMS && sh build-bsnes.sh bsnes-mercury-gamebird.tar.xz arm-build)
```

To install a modified build, power off the handheld and mount its card on
Linux. Back up the file to be replaced. Copy the desired `arm-build` output
to the matching location below, preserving ownership and permissions.

| Build output | Partition | Directory |
| --- | --- | --- |
| `mednafen_supafaust_libretro.so` | GAMEBIRD-DATA | `retroarch/config/cores/` |
| `bsnes_mercury_performance_libretro.so` | rootfs | `usr/lib/arm-linux-gnueabihf/libretro/` |

Unmount both filesystems before booting. No signing key is needed.
Changing either file changes its factory checksum. Preserve the applicable
license texts, notices, corresponding source, patch and build instructions
when distributing these builds.
