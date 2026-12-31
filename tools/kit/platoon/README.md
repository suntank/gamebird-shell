# Plastic Platoon for Game Bird RC5

The upstream source is [suntank/plasticPlatoon at a8954e00](https://github.com/suntank/plasticPlatoon/tree/a8954e00ba485395f13b61fba9e9af9e8920af2d). The unmodified client reproduced the RC4 binary byte for byte with the 29 December 2026 build date. The RC5 build fixes display labels only. The handheld SDL name is `GameBird Controls`. The four bindings in `baseq2/gamebird.cfg` remain unchanged.

| Physical key | Logical SDL binding | Default |
| --- | --- | --- |
| North (X) | BTN_WEST | Aim down sights |
| West (Y) | BTN_NORTH | Modifier and Use |
| East (A) | BTN_SOUTH | Fire |
| South (B) | BTN_EAST | Jump |

## Rebuild the client

Use a Linux host with GNU Make, the armhf cross compiler and binutils, and the matching SDL2 SDK. The original build used Ubuntu `arm-linux-gnueabihf-gcc` 13.3.0-6ubuntu2~24.04.2. The SDK directory has SDL2 and arm-linux-gnueabihf include directories and libSDL2.so at its root. The SDK's SDL2 library has SHA-256 `6d20642359e1cf42f1f091654cc1c2e0bf063b7c6c54cb478344ddf36bc4b179`.

The release source archive contains the patched code. Extract it into a fresh build directory with the SDK alongside it and run the following commands from there.

```sh
tar xzf plastic-platoon-client-source.tar.gz
ln -s /path/to/armhf-sdk sdk
cd plastic-platoon-client
bash tools/kit/platoon/build-arm.sh
sha256sum ../quake2
```

The release binary SHA-256 is `07ca7009d1724dd0f6f50dbec5b4ce46c8d7d7497dfeb251d29612d6720a2b71`. To use the upstream tree instead of the archive, check out the pinned revision in a clean directory and apply `patch -F0 -p1 < physical-buttons.patch` before building. The patch uses exact line numbers for that revision.

## Stage and test the image overlay

From the shell repository, supply a Git checkout of the upstream source, an SDK, the original RC4 game directory, and an empty output directory. Install qemu-arm or set QEMU_ARM to its path. The script reads only the pinned Git archive, validates the RC4 inputs, builds with two jobs, compares dependencies, and checks every bind line. The upstream input and HUD tests run on the host. A static ARM test exercises the real label resolver, split profiles, compact menu values, and player-tip drawing at 240×240 and in 120×240 split views. It simulates pad names and the display backend.

```sh
tools/kit/platoon/stage.sh "$PLATOON_REPO" "$ARMHF_SDK" "$RC4_GAME" build/pp-rebuild
tools/kit/platoon/source.sh "$PLATOON_REPO" build/pp-rebuild/plastic-platoon-client-source.tar.gz
```

Overlay only `payload/` on the RC4 game directory in the image. The launcher, renderer, game module, music, effects, graphics, maps, and existing saves stay untouched. Include the source archive alongside the image. On hardware, verify the aim prompt and the modifier plus Select chord, then recheck with an external pad in a second seat.
