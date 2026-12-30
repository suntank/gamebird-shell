# Mupen64Plus-Next distribution notes

GameBird retains the Mupen64Plus-Next libretro core as a compatibility fallback
for Nintendo 64 games. The lighter RetroPie lr-mupen64plus core is the default
on Pi Zero 2 W hardware.

- Project: https://github.com/libretro/mupen64plus-libretro-nx
- License: GNU General Public License, version 2 (GPL-2.0)
- Source revision: `f275caf4b2bfa1e6d1c51636746ea793f3d80320`
- Source archive SHA-256: `1810b7bbdc4abfdeee8a9f7f99c4a91dab601a228935802317c25a43d7cf9dbb`
- Upstream Git tree: `372a50ca9149895ad9db2dee4f3fea4b06059a3c`
- Build target: `platform=rpi3-mesa` (32-bit ARM Cortex-A53, NEON, GLES2)
- Installed core: `mupen64plus_next_libretro.so`

When distributing a GameBird image or console containing the compiled core,
include its complete corresponding source and GPL license. The production
image stores the source archive, license and cross-build instructions under
`/data/gamebird-shell/licenses/Mupen64Plus-Next/`.

The current GitHub tarball has a different archive checksum from the earlier
download. All 2,282 tracked files and their modes matched the pinned revision.
Reinstating the omitted Git submodule entry for
`mupen64plus-rsp-paraLLEl/lightning/gnulib` in a temporary index reproduced
the upstream tree ID. The Raspberry Pi 3 Mesa build leaves that plugin off
and needs no files from the submodule.
