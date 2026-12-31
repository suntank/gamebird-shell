# PlayStation comparison for the spare-kit trial

The older Game Bird is also slow according to the owner. The recalled smooth experience was on a Pi Zero 2 W running RetroPie. The September disk is a comparison point only. It has no installation under `/opt/retropie`, and neither its runtime performance nor the RetroPie core revision can be inferred from it.

## What is on the two Game Bird disks

Read-only checks used the backing disk named by the September VM and the final RC6 raw disk. The RC6 values also matched the release readback inventory. Only known system and emulator files were checked. No personal games, saves or BIOS content were examined.

| Binary | SHA-256 |
| --- | --- |
| RetroArch on both | `808c6e1df929d85a02942eeacc5f009e03874f469a50c32deb1d10fe45494cd9` |
| September PCSX-ReARMed | `c4d38116493c44b9048ca32ff6ae7505f94644a00ede0a1a41b7db5bf80cb5d3` |
| RC6 PCSX-ReARMed | `54000ce46dc260cfa05a665829cad123e79a0a21c18dd946b91e6d87fc891c99` |
| RC6 core source archive | `903b946f7abb5eeb0bf50dd03e059f4eb884de34e9415b23f3f32efc74b1e6fe` |

- Both run RetroArch 1.20.0, Git b2ceb50, with the same PS1 launch template. The shared profile precedes the PS1 profile and generated input overlay. The older global file explicitly selected 60 Hz, vsync, swap interval 1, no filtering, no hard sync, no frame delay, no rewind, no run-ahead, no preemptive frames and synchronized audio. RC6 pins the latter performance settings in its PS1 profile and inherits 60 Hz, vsync and swap interval 1 from RetroArch defaults. The real display timing still needs a capture.
- Both target threaded OpenGL at the display's selected resolution and ALSA `hw:0,0` with rate control, resampler quality 0 and a base 64 ms buffer. The libasound, EGL, Mesa EGL, GBM, GLESv2, Gallium and libdrm binaries matched individually. Both enable vc4-kms-v3d and the MIPI DBI SPI overlay, with `arm_boost=1` and no governor override found on the kernel command line. Governor, thermal state, clocks, panel operation and HDMI state during a game remain unmeasured.
- Both cores report r26, 32-bit ARMv8 PIC, ari64 and NEON GPU. September reports `2e3c103e` and Raspbian GCC 14.2.0. RC6 reports `2e3c103` and Ubuntu GCC 13.3.0. The older shortened ID agrees with the RC6 revision prefix. Exact September flags and any local source edits are unknown.
- Both profiles use automatic BIOS and region selection, dynamic recompilation, automatic dynarec threading, enabled GPU threading and disabled NEON resolution enhancement and dithering. Both target the dedicated PS1 BIOS folder. RC6 ships it empty. BIOS availability on the owner's machines is unknown.
- September disabled frameskip. RC6 enables adaptive skipping at interval 1. In the pinned `frontend/libretro.c`, a low-buffer warning can trigger a skipped render, and enabling this setting also requests a larger buffer. Run the same RC6 binary with only `pcsx_rearmed_frameskip_type` changed to isolate this option. Do not infer that reducing buffering improves audio.

## Exact RC6 rebuild

A fresh extraction of the RC6 source archive reproduced the installed core byte for byte. GCC used `-marm -mcpu=cortex-a53 -mfpu=neon-fp-armv8 -mfloat-abi=hard -fPIC -ffast-math -Ofast` for the libretro frontend, with `USE_ASYNC_GPU`, `USE_ASYNC_SPU` and `NDRC_THREAD`. The archive lacks Git metadata. Preserve both the original embedded revision and build time, which also affect the linker build ID. Use the same GCC 13.3.0 cross toolchain in scratch space outside any repository.

```sh
tar -xzf pcsx-rearmed-2e3c103.tar.gz
cd pcsx
printf '#define REV "r26-61-g2e3c103"\n' > include/revision.h
SOURCE_DATE_EPOCH=1798539236 make -o include/revision.h -f Makefile.libretro \
  platform=rpi3 -j2 GIT_VERSION='" 2e3c103"' \
  CC=arm-linux-gnueabihf-gcc CXX=arm-linux-gnueabihf-g++
sha256sum pcsx_rearmed_libretro.so
```

## Functional evidence

The exact ARM frontend ran the original synthetic program from `tools/kit/test-psx.c` under qemu-arm with null video, the ALSA null PCM and a disposable profile. Each run completed 120 calls, 2 seconds of nominal emulated time, 88,136 core stereo frames and 96,412 output frames. The null PCM intentionally exercises low-buffer behavior. It reported a shortage on every monitored call. This does not predict real device speed or audio quality.

| Core and options | Non-null / duplicate callbacks | Minimum request | ALSA buffer at 48 kHz |
| --- | ---: | ---: | ---: |
| September and original options | 120 / 0 | 0 ms | 3,072 frames |
| RC6, adaptive | 116 / 4 | 128 ms | 6,144 frames |
| RC6, skip disabled | 120 / 0 | 0 ms | 3,072 frames |

The same frontend also loaded both SNES cores with original synthetic NTSC and PAL fixtures. All four runs completed 120 video submissions with audio. The reported frame rates were 60.099 or 60.100 Hz for NTSC and 50.007 Hz for PAL. Gap and error reporting was tested separately with injected synthetic ALSA and display results. No physical timing or listening result is claimed.

## RetroPie as a separate historical reference

The [RetroPie 4.8 release](https://github.com/RetroPie/RetroPie-Setup/releases/tag/4.8) lists RetroArch 1.10.0. [Raspberry Pi revision 902120](https://www.raspberrypi.com/documentation/computers/raspberry-pi.html) gives CPU field 2. [The 4.8 platform script](https://raw.githubusercontent.com/RetroPie/RetroPie-Setup/4.8/scriptmodules/system.sh) maps that field to rpi3, with Cortex-A53 and NEON on a 32-bit system. The script supports Mesa/KMS and legacy VideoCore/DispmanX, so the display path needs independent confirmation.

[The 4.8 launcher](https://raw.githubusercontent.com/RetroPie/RetroPie-Setup/4.8/scriptmodules/supplementary/runcommand/runcommand.sh) changes and restores CPU scaling only when configured. [Runcommand documentation](https://raw.githubusercontent.com/RetroPie/RetroPie-Docs/master/docs/Runcommand.md) describes ondemand as the Pi default. The historical unit's governor is unknown.

[The package builder](https://raw.githubusercontent.com/RetroPie/RetroPie-Setup/4.8/scriptmodules/packages.sh) can store the Git revision in `retropie.pkg`. A surviving build's metadata or binary hash could establish a more precise comparison. No matching historical package metadata was available. The [current core installer](https://raw.githubusercontent.com/RetroPie/RetroPie-Setup/master/scriptmodules/libretrocores/lr-pcsx-rearmed.sh) tracks libretro upstream, selecting ari64 and NEON on compatible ARM targets. It passes `THREAD_RENDERING=0`, but [current Makefile.libretro](https://raw.githubusercontent.com/libretro/pcsx_rearmed/master/Makefile.libretro) and [Makefile](https://raw.githubusercontent.com/libretro/pcsx_rearmed/master/Makefile) do not consume that switch. A historical GPU threading choice remains unverified.

### Release-specific comparison

The [4.8 PCSX module](https://github.com/RetroPie/RetroPie-Setup/blob/4.8/scriptmodules/libretrocores/lr-pcsx-rearmed.sh) selected lr-pcsx-rearmed as the PS1 default, tracked libretro master, and set `ARCH=arm DYNAREC=ari64 HAVE_NEON=1 BUILTIN_GPU=neon THREAD_RENDERING=0` for this class of board. The [4.8 frontend](https://github.com/RetroPie/RetroPie-Setup/blob/4.8/scriptmodules/emulators/retroarch.sh) used RetroPie’s v1.10.0 fork, enabled threaded video on ARM and set up udev. The installed Game Bird uses the Debian ARM RetroArch 1.20.0 build with linuxraw for handheld input. Both target an accelerated ARM core. Frontend timing and display presentation on the actual handheld still need measurement.

The historical scripts were inspected directly at tag 4.8. The module tracked a moving core branch, so the tag alone does not establish the binary that ran on an individual handheld. Historical release script SHA-256 values follow.

| File | SHA-256 |
| --- | --- |
| lr-pcsx-rearmed.sh | 9634012df0744d18df9abdae30aa4cad8f25a681e118336a204a9c29d480b6a5 |
| retroarch.sh | 77f74cabf8c228508c1194f6bf3ad6ab20e4df52306ee21b25872b930a7f329a |
| runcommand.sh | 0c85ce55d2bdb61fbc838cf70ea1f078fe4a6b7f927b99d758f1d019ed24967f |
| system.sh | d03d7571468852d99604858e9e55d737e41d9be98726e2babb17195de3661c0d |
