# Game Bird bsnes-mercury Performance trial

**Modified by Game Bird on 31 December 2026.** This variant fixes copier-header detection in the normal and special libretro load paths. It builds on the RC6 Game Bird version of [bsnes-mercury](https://github.com/libretro/bsnes-mercury). Both changes are in `target-libretro/libretro.cpp`. The patch is distributed under GPL-3.0-or-later with the same notices and warranty disclaimer as the RC6 source.

A 512-byte copier header precedes a cartridge image made of 32 KiB banks. RC6 stripped that header only for payloads divisible by 512 KiB. The patch uses the same 32 KiB test as `ananke/heuristics/super-famicom.hpp`. This changes the pointer and length supplied to the emulator in memory. The archive and cartridge file on disk remain untouched.

## Source, licensing and build

Distribute the corresponding source, build and installation scripts and notices together with the core. Retain this dated change notice, `build-bsnes.sh`, `bsnes-header.patch` and the RC6 archive `bsnes-mercury-gamebird.tar.xz`. The archive contains the license texts, component attributions, prior changes and the free startup implementation. See `LICENSE`, `debian/copyright`, `spc700/LICENSE` and `GAMEBIRD.txt` inside it. The [GPL v3 text](https://opensource.org/license/gpl-3.0) describes source and installation requirements. This patch leaves the RC6-built StackBlender SPC700 implementation intact.

From the directory holding the script and patch, use the RC6 source package with SHA-256 `f7c27f3c59ded3816dce6a0e5cd82e186c9b0dbe6e6190cbe3611be6e31faf8e`. The offline build requires GNU patch, make, Python 3, GNU ARMhf binutils and arm-linux-gnueabihf GCC/G++ with target development headers. The trial used GCC 13.3.0.

```sh
sh build-bsnes.sh bsnes-mercury-gamebird.tar.xz corrected
sha256sum corrected/bsnes_mercury_performance_libretro.so
```

The expected ARMhf binary SHA-256 is `f4dcfee72acd7155b6cd5f3fb2e8a96bc3bd2e54eb60cb52cb2f5c02e57c1939`. Keep this variant separate from the protected RC6 core and select its absolute path with RetroArch's `-L` argument. The two variants intentionally share the same core name and options. To identify the selected build, check its digest. Use separate save and state directories for trial runs.

## Regression case

The scratch test uses original code from `make-probe.py`. Zero-pad the plain 32 KiB cartridge to 1,280 KiB, set its size code at offset `0x7fd7` to 11, and update the checksum and complement as in the generator. Prefix 512 zero bytes to a second copy. Test both as individual ZIPs containing one deflated SMC. The resulting member sizes are 1,310,720 and 1,311,232 bytes.

With the header present the old core left SRAM erased. The patched core and Supafaust both produced the expected boot marker. With the header absent all three advanced. Reverting the two lines and rebuilding reproduced the original RC6 ARM binary byte for byte. This synthetic check exercises the standard load path. The special subsystem path received the same correction but was not run separately.
