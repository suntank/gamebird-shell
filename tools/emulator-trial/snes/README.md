# SNES core trial

Beetle Supafaust 1.29.0 comes from [libretro/supafaust at 642d1d1](https://github.com/libretro/supafaust/tree/642d1d1b6684aa7e306a02a89885f3f5456a5157). This trial builds the unmodified source with the upstream `rpi3` target. That target uses ARM32 hard float, Cortex-A53 and NEON, matching the Zero 2 W.

## Source and build record

* [Upstream source archive](https://codeload.github.com/libretro/supafaust/tar.gz/642d1d1b6684aa7e306a02a89885f3f5456a5157) saved as `supafaust-642d1d1.tar.gz`, SHA-256 `257b3e3d5c6a1db16b9fe8d3b6fff956732df7d8c8b0a4865ca6d6534fc9145c`.
* The [Libretro core guide](https://docs.libretro.com/library/mednafen_supafaust/) lists GPL-2.0-or-later, consistent with the Mednafen source notices. For distribution under [GPL v2 section 3(a)](https://opensource.org/license/gpl-2.0), include the exact archive, this build script, the installation scripts, and upstream `COPYING`. Preserve the notices in the archive, including the RetroArch team's permissive notice in `libretro.h`.
* The trial used GNU make, arm-linux-gnueabihf-g++ 13.3.0 and ARM binutils. The output needs the target's standard libstdc++, libgcc_s, libm, libc and armhf loader. Two builds produced the same stripped binary with SHA-256 `1ee427ebb97b48a963d89e0449debad1a536358a8117a8055a87d02d6780179c`.

From this directory, with the source archive available locally, run the following offline build.

```sh
./build-supafaust.sh supafaust-642d1d1.tar.gz arm-build
sha256sum arm-build/mednafen_supafaust_libretro.so
```

## Selection and compatibility

* The [upstream README](https://github.com/libretro/supafaust/blob/642d1d1b6684aa7e306a02a89885f3f5456a5157/README.md) recommends 900 MHz for most games and 1.2 GHz for heavy SuperFX, SA-1 and CX4 titles. These are guidelines. Measure on a real handheld before deciding which core to ship.
* The [libretro interface](https://github.com/libretro/supafaust/blob/642d1d1b6684aa7e306a02a89885f3f5456a5157/libretro.cpp) declares `smc|swc|sfc|fig`, as the guide states. RetroArch extracts ZIP or 7z content. An archive with a single supported cartridge avoids selection ambiguity. The core handles up to 8 MiB after removing a 512-byte copier header when the payload is a multiple of 32 KiB.
* The guide shows both renderer choices. In this revision `retro_load_game` forces `mt` after applying the option. The Linux build supports thread affinity. The trial uses the upstream quad-core suggestion of CPU pairs 0–1 and 2–3. If those CPU sets are unavailable, both masks can be set to `0x0`. Keep the VBlank start for responsive input. Internal audio resampling disabled means native sample rate to RetroArch. Changes take effect on reload.
* `mednafen/config.h` and `mednafen/snes_faust/apu.cpp` select the SPC700 startup simulation. The alternate IPL include is absent. The DSP-1 implementation uses the synthesized data table in `cart/dsp1-datarom-synth.h`. The CX4 table generator is shown in `cart/cx4.cpp`. No external boot firmware, original IPL or game image is needed for these tests.
* The [cartridge initializer](https://github.com/libretro/supafaust/blob/642d1d1b6684aa7e306a02a89885f3f5456a5157/mednafen/snes_faust/cart.cpp) implements DSP-1, DSP-2, SuperFX, SA-1, S-DD1 and CX4. The source also includes MSU1 support for sidecar files. Names such as OBC1, SPC7110, DSP-3 and DSP-4 in detection code have no corresponding initializer. Keep the RC6 bsnes-mercury Performance option for broader chip coverage, including OBC1 and SPC7110. Compatibility varies per game.
* Use isolated saves per trial. A save state belongs to the core and architecture that produced it. Upstream cautions against importing untrusted states.

## Reproducing the functional probe

Use a new scratch directory. Set `kit` to this directory, `include` to the extracted upstream directory containing `libretro.h`, and `core` to the absolute path to the ARM .so. Set `options` to this directory's `options.cfg` for Supafaust or RC6's `config/retroarch-bsnes-options.cfg` for bsnes. `runtime/lib` must contain the target loader and libraries.

```sh
set -eu
python3 "$kit/make-probe.py" fixtures
arm-linux-gnueabihf-gcc -O2 -Wall -Wextra -I"$include" "$kit/test-snes.c" \
    -L"$(dirname "$core")" -l:"$(basename "$core")" -o probe
for variant in plain pal dsp1 dsp2 superfx cx4 sa1 sdd1; do
    qemu-arm -cpu max -L "$runtime" -E LD_LIBRARY_PATH="$(dirname "$core"):$runtime/lib" \
        ./probe "fixtures/$variant.sfc" "$options"
done
```

The generator writes original 65816 code and an SPC700 noise test to scratch. Exclude generated files from the trial package. B changes the blue channel. A counter changes red each frame. The standard cartridges write a marker, counter and input to SRAM. Tests exercise NTSC, PAL, nonzero stereo, save-state serialization, DSP-1/2 arithmetic, the SuperFX version register, CX4 and SA-1 mirrored RAM, and an S-DD1 bank register. They do not simulate a demanding cartridge workload.

The separate RC6 RetroArch 1.20.0 test used `--max-frames=32`, a null video driver, SDL2 dummy audio and an empty save folder per run. Check for an 8192-byte SRAM file starting with hex `6e` and a frame count near 32. Both cores passed plain SFC, headerless SMC, headered 512 KiB SMC, ZIP and 7z containing one plain SFC. Only Supafaust advanced on headered 32 KiB SMC. RC6 bsnes checks the payload against a 512 KiB boundary in `target-libretro/libretro.cpp`, so its copier header detection differs. These results measure boot and I/O behavior under QEMU. Frame pacing, sustained throughput and speaker output still require a physical test.
