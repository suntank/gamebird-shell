# Game Bird cartridge cores

This release includes three independently built libretro cores for five systems. The licenses below permit commercial distribution subject to their conditions. Keep this notice, the complete license directory and the corresponding source archive with each copy. The emulator licenses do not grant rights to games, trademarks, artwork or console firmware.

| Systems | Project and license | Exact upstream revision |
| --- | --- | --- |
| Game Boy, Game Boy Color, Game Boy Advance | [mGBA 0.10.5](https://github.com/mgba-emu/mgba/blob/0.10.5/LICENSE) · MPL 2.0 | 26b7884bc25a5933960f3cdcd98bac1ae14d42e2 |
| NES | [QuickNES Core](https://github.com/libretro/QuickNES_Core/blob/19249b49fc7432598faad0989ee2fd4d5df6b257/LICENSE) · GPL v2 | 19249b49fc7432598faad0989ee2fd4d5df6b257 |
| Genesis / Mega Drive cartridges | [ClownMDEmu](https://github.com/Clownacy/clownmdemu-libretro/tree/a4e557c73258e890fd94542d88c6249d8d98ed75) · AGPL v3 or later | a4e557c73258e890fd94542d88c6249d8d98ed75 |

These builds use unmodified upstream emulator code. The source selection excludes unrelated platforms, media and test ROMs. The archive includes the used submodule sources and a revision list. The additional build script can be used, copied, modified and redistributed with the corresponding source. No official BIOS is needed. mGBA uses high-level emulation. QuickNES HD packs and ClownMDEmu CHD support are disabled.

mGBA is copyright Jeffrey Pfau and contributors. Retain the MPL text, the inih BSD notice (Ben Hoyt) and the LGPL 2.1 terms for blip_buf (Shay Green). QuickNES includes LGPL components by Shay Green and others, Mitsutaka Okazaki's emu2413 and libretro headers. ClownMDEmu includes Clownacy's AGPL and permissively licensed components, dr_libs, stb_vorbis and libretro headers. See the source headers and the license files here for individual authors, permissions, conditions and warranty disclaimers. The libraries may be modified, replaced and relinked. Reverse engineering to debug modifications is permitted.

## Obtaining source and installing a modified build

Power the console off and mount the GAMEBIRD-DATA partition on a Linux computer. Source is supplied directly on that partition at `gamebird-shell/third-party-source/cartridge-cores.tar.xz`. License files are in `gamebird-shell/licenses/cartridge`. No network access, keys or online account are required to replace a core.

Copy the archive to an empty working directory outside a Git checkout. The reference build used Ubuntu with GCC 13 ARM hard-float cross tools, CMake 3.28, GNU Make, Bash and xz. Install the Debian-family packages `gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf libc6-dev-armhf-cross cmake make xz-utils`. In that directory run

```sh
tar -xf cartridge-cores.tar.xz
bash build-cartridge-cores.sh
```

The script produces the files in `cores/`. Back up the corresponding library and replace it under `retroarch/config/cores/` on GAMEBIRD-DATA using its original filename. Preserve permissions and safely unmount the card before booting. A modified binary will differ from the factory checksum in `gamebird-shell/licenses/core-binaries.sha256`. The console does not require a manufacturer signature. Old save states may be incompatible with new builds.

Distributors who modify the software must provide corresponding source and installation information under the applicable terms. Keep license and change notices with the source. For modified AGPL software that supports remote network interaction, follow section 13 as applicable. See the [MPL FAQ](https://www.mozilla.org/en-US/MPL/2.0/FAQ/), [GPL v2](https://opensource.org/license/gpl-2-0) and [AGPL v3](https://opensource.org/license/agpl-v3).
