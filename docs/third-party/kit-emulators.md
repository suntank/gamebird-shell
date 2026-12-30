# Emulator sources on the Game Bird kit

The data partition contains `gamebird-shell/licenses` and
`gamebird-shell/third-party-source`. Mount the data partition on Linux to
read them. The kit does not need an active network share.

| Component | Source and build material |
| --- | --- |
| RetroArch | `third-party-source/retroarch-bsnes` contains the source package description, original and Debian archives, checksums, notices and the GPLv3 text. Extract with `dpkg-source -x retroarch_1.20.0+dfsg-2.dsc` and see `debian/rules`. |
| bsnes-mercury Performance | `third-party-source/bsnes-mercury/bsnes-mercury-gamebird.tar.xz` includes the patched source, StackBlender's free SPC700 startup implementation and build scripts. See `GAMEBIRD.txt` alongside the archive. |
| Mupen64Plus | See [the stock build record](lr-Mupen64Plus.md) and `licenses/lr-mupen64plus`. |
| Mupen64Plus Fast Mode | Use the stock upstream archive and `licenses/GameBird-Fast-Mode`. See `CHANGES.txt` for the release patches, build commands and independent SPI display helper. |
| Mupen64Plus-Next | See [the Next build record](Mupen64Plus-Next.md) and `licenses/Mupen64Plus-Next`. |
| PCSX-ReARMed | See [the ARM build record](pcsx-rearmed.md), `licenses/build-pcsx-rearmed.sh` and `third-party-source/pcsx-rearmed-2e3c103.tar.gz` with submodules. |

For mGBA, QuickNES and ClownMDEmu, see the [cartridge source and installation guide](cartridge-cores.md).
The three added core binaries, corresponding source and notices are also
included in the RC1 offline update.

The writable partition holds the cartridge, Mupen64Plus and PCSX binaries in
`retroarch/config/cores`. Replacements must match the ARMhf architecture,
RetroArch ABI and paths in `gamebird-shell/config/systems.d`. The packaged
SNES core and RetroArch executable reside in the protected root. To replace
these offline, install the rebuilt ARMhf packages on the root filesystem.
The Game Bird SNES build omits the profile ROMs and replaces the embedded
sound processor startup program. Installing the stock package can restore
the original firmware. Test audio and timing whenever replacing this core.

Keep the console powered off while the card is mounted on another computer.
Unmount both filesystems before returning the card to the console.

To verify the eight ARMhf files on the writable partition, run
`sha256sum -c gamebird-shell/licenses/core-binaries.sha256` from the root of
that partition. For the SNES core run
`sha256sum -c /data/gamebird-shell/licenses/protected-cores.sha256` from
the root of the protected partition with the data partition mounted at
`/data`. The release maintainer should check source and binary versions
after OS updates. Verify source completeness, including any distribution-specific
patches and dependencies, for the entire shipping image. Include the notices,
source and applicable build and installation information for recipients under
the terms of [GPLv2](https://opensource.org/license/gpl-2.0) and
[GPLv3](https://raw.githubusercontent.com/libretro/RetroArch/master/COPYING).
