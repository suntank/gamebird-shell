# PCSX-ReARMed redistribution record

GameBird uses the PCSX-ReARMed libretro core from:

- Project: https://github.com/notaz/pcsx_rearmed
- Revision: `2e3c103eed6e81f5ee2e480df1bdcf4bc03c06b5`
- libchdr revision: `9ccd3a78e239246ee6e1166e1be82ab0ff0dcddb`
- libretro-common revision: `692124dbd8a0b2f5526b48f3bc2026421754e3c5`
- libpicofe revision: `6a4473cc062dddd8a66d488677ac79e278d578c5`
- warm revision: `a6f015da3b10b82a476250793645c071340decbc`
- License: GNU General Public License version 2 (GPLv2)
- Build target: `platform=rpi3` (ARM32 Cortex-A53, ari64 dynarec, NEON GPU)

The 29 December 2026 kit includes the pinned checkout with these four
submodules under `/data/gamebird-shell/third-party-source`. To reproduce
the cross-build with GCC/G++ 13.3.0, copy the archive to a writable directory
outside any Git checkout. The explicit version restores the revision that
Make read from Git during the original build. The separate `licenses/build-pcsx-rearmed.sh`
fetches the same source revisions for a native ARM build.

```sh
tar -xzf pcsx-rearmed-2e3c103.tar.gz
cd pcsx
make -f Makefile.libretro platform=rpi3 -j3 GIT_VERSION='" 2e3c103"' \
  CC=arm-linux-gnueabihf-gcc CXX=arm-linux-gnueabihf-g++
```

| File | SHA-256 |
| --- | --- |
| `pcsx-rearmed-2e3c103.tar.gz` | `903b946f7abb5eeb0bf50dd03e059f4eb884de34e9415b23f3f32efc74b1e6fe` |
| `pcsx_rearmed_libretro.so` | `54000ce46dc260cfa05a665829cad123e79a0a21c18dd946b91e6d87fc891c99` |

The kit excludes PlayStation games and Sony BIOS files. PCSX-ReARMed can use its HLE
BIOS, but compatibility improves when an owner supplies a BIOS obtained from
their own hardware. User-provided BIOS files belong in RetroArch's `system`
directory on the writable GameBird data partition. GameBird's PlayStation
profile points this to `/data/gamebird-shell/roms/psx/bios`. The optional
authenticated ROM share exposes this folder as `GameBird/psx/bios`.

Keep the source archive, license, copyright notices, build script and this
record together with the installed core.
