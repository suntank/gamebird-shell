# Handheld PlayStation motion

The threaded video queue can be full of a repeat when PCSX-ReARMed submits its next picture. The Game Bird helper forwards every new picture and one of every twelve consecutive null repeats, so a static screen still redraws periodically. It wraps only libretro's video callback and has no logging, timing or audio hooks. Overlay timers based on submitted frames can run slower on a still screen.

The launcher selects this helper only for the kit's RetroArch, PCSX core and PS1 profile on the built-in display. It stages private options with adaptive frame skipping disabled in the Continue directory. The normal PS1 profile requests 64 ms of audio. Existing user latency overrides retain priority. The launcher's staging directory is removed on return. TV mode, existing preloads, other cores and kits without the helper use the original profile.

## Build and verify

Run from a private scratch directory. Set `PSX` to this source directory and `INC` to the folder containing RetroArch 1.20's libretro.h. The kit installs the ARM output at `/usr/local/lib/gamebird/gamebird_psx_motion.so` on its protected partition. A host test needs Bubblewrap and a native gblaunch.

```sh
"$PSX/build.sh" ./gamebird_psx_motion.so
python3 -B "$PSX/test-launch.py" /path/to/host/gblaunch
"$PSX/test.sh" "$INC"
CC=arm-linux-gnueabihf-gcc QEMU=/path/to/qemu-arm RUNTIME=/path/to/armhf-sysroot \
    "$PSX/test.sh" "$INC"
```

The fixture checks the dynamically loaded library against an unfiltered run. The launcher test uses a scratch catalog and private mounts for each display mode, a missing helper, an existing preload, a different core and a different system.
