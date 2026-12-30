# lr-Mupen64Plus distribution notes

GameBird uses RetroPie's older lr-mupen64plus core as the default for Nintendo
64 games because it performs better than Mupen64Plus-Next on the Pi Zero 2 W.

- Project: https://github.com/RetroPie/mupen64plus-libretro
- License: GNU General Public License, version 2 (GPL-2.0)
- Source revision: `3d195fc025c99d0d644bc30742431b65b5f5b7e5`
- Source archive SHA-256: `f3f80fd37b9197559198cfc865e01ace36b934e09adc6fa50e5bdde9eba2e085`
- Build target: `platform=rpi3-mesa` (32-bit ARM Cortex-A53, NEON, GLES2)
- Compatibility flag: explicit `-marm` for every C/C++ translation unit. This
  keeps the core's libco ARM context switch compatible with modern compilers,
  which otherwise default parts of the build to Thumb mode.
- Installed core: `mupen64plus_libretro.so`
- Installed core SHA-256: `913668c19115dc9467fe28a79983610688718ae79b9b04daeec061365ef59ca1`

The Game Bird build of 29 December 2026 uses the upstream archive in
`/data/gamebird-shell/licenses/lr-mupen64plus`. The only stock source change
removes a conflicting GLdouble typedef already supplied by Khronos headers.
The cross compiler was GCC/G++ 13.3.0. From the license directory, set
`sdk` to an absolute directory containing the ARMhf development headers
and link libraries for Mesa GLES2 and EGL. Then run these commands in a
writable workspace with the archive.

```sh
mkdir stock
tar -xzf source-3d195fc0.tar.gz --strip-components=1 -C stock
cd stock
sed -i '/typedef GLfloat GLdouble;/d' libretro-common/include/glsm/glsm.h
CFLAGS="-marm -I$sdk" CXXFLAGS="-marm -I$sdk" LDFLAGS="-L$sdk" \
  make -j4 platform=rpi3-mesa GIT_VERSION= \
    CC=arm-linux-gnueabihf-gcc CXX=arm-linux-gnueabihf-g++
```

The Fast Mode release uses the same upstream archive. Its build script,
patches, SPI presenter source and rebuild instructions are in the adjacent
`GameBird-Fast-Mode` directory. From a writable copy of that directory,
use the same cross compiler and SDK with a fresh output directory.

```sh
CFLAGS="-I$sdk" CXXFLAGS="-I$sdk" LDFLAGS="-L$sdk" \
  CC=arm-linux-gnueabihf-gcc CXX=arm-linux-gnueabihf-g++ \
  bash profile-lr.sh ../lr-mupen64plus/source-3d195fc0.tar.gz ../fast-build release
```

| Installed component | SHA-256 |
| --- | --- |
| `mupen64plus_gbfast_libretro.so` | `a4b9130f320858b3ad05dfb96ba1ac5c6f16d716a2e4a6fb4bda68eb38fd8c1f` |
| `gamebird_n64_spi.so` | `7fd2ee376e4478aa5b390f658072764d5b71a9564bb1062fa79ed76151a7b0da` |

Mupen64Plus-Next remains installed as a fallback for games that require its
newer compatibility fixes, but GameBird Shell does not select it by default.
