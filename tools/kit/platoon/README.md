# Plastic Platoon for Game Bird HDMI trial

The upstream source is [suntank/plasticPlatoon at a8954e00](https://github.com/suntank/plasticPlatoon/tree/a8954e00ba485395f13b61fba9e9af9e8920af2d). The unmodified client reproduced the RC4 binary byte for byte with the 29 December 2026 build date. The RC5 display labels are retained. This build adds HDMI sound and HUD margins, USB SNES pad support and an analog menu fix. The handheld SDL name is `GameBird Controls`. The four bindings in `baseq2/gamebird.cfg` remain unchanged.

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

The trial binary SHA-256 is `bdff72249b3e76eb53ceff227a932c3c32c4b2d5db7cd4b66523786328439d6c`. To build directly from the pinned upstream revision, start with a clean checkout and apply the three patches in order from its root.

```sh
patch -F0 -p1 < "$PATCH_DIR/physical-buttons.patch"
patch -F0 -p1 < "$PATCH_DIR/tv-controllers.patch"
patch -F0 -p1 < "$PATCH_DIR/tv-menus.patch"
```

## Stage and test the image overlay

From the shell repository, supply a Git checkout of the upstream source, an SDK, the original RC4 game directory, and an empty output directory. Install qemu-arm or set QEMU_ARM to its path. The script reads only the pinned Git archive, validates the RC4 inputs, builds with two jobs, compares dependencies, and checks every bind line. The input and HUD tests run on the host. The virtual controller test requires SDL2 development headers with SDL_JoystickAttachVirtualEx (SDL 2.24 or later). A static ARM test exercises the real label resolver, split profiles, compact menu values, and player-tip drawing at 240×240 and in 120×240 split views. It simulates pad names and the display backend.

```sh
tools/kit/platoon/stage.sh "$PLATOON_REPO" "$ARMHF_SDK" "$RC4_GAME" build/pp-rebuild
tools/kit/platoon/source.sh "$PLATOON_REPO" build/pp-rebuild/plastic-platoon-client-source.tar.gz
```

Overlay only `payload/` on the RC4 game directory in the image. The game launcher now selects HDMI and a 640×480 mode when the TV marker exists. Keep the executable bit on launch.sh and quake2. The renderer, game module, music, effects, graphics, maps, and existing saves stay untouched. Include the source archive alongside the image. On hardware, verify the aim prompt and the modifier plus Select chord, then recheck with an external pad in a second seat.

## Physical test

With HDMI connected, check TV audio in the menu and game. Try one tilt,
neutral, then another tilt with an Xbox or Logitech stick. Connect the two
081f:e401 SNES adapters alongside those controllers. Both SNES pads should
use the physical layout above with their own D-pad. Check the outer HUD
corners in single player and split screen. Menus and the single-player
HUD keep their 5% outer inset. At 640×480, split-screen gameplay leaves
24 pixels along the TV sides and 6 pixels beside a vertical divider.
The sight and split divider stay in place. Recheck the
handheld display, sound, and controls at 240×240 with HDMI disconnected.

In each split layout, open Quartermaster, Collection and the pause menu.
Check prices, currency, tabs, prompts and the last row while scrolling.
Select Reinforced Body and check its tier portrait on the right of the
highlighted offer. Try an unaffordable upgrade and check the price and star.
In the barracks, stand by the shop with a perk and an ultimate equipped.
The direction banner should sit above each player's name and health.
The badges and charge meter should line up at the bottom left, below the
shop prompt and clear of the selected weapon. Check a pickup and a full
charge, then switch to a two-player split and repeat.
Open Options and verify the name grid and button assignments. The HDMI
layouts use whole-pixel font scaling and keep text inside each player's
visible area. Run `sh tests/screen_image/run_tv_menu_tests.sh` from the
patched client root to check draw positions and text scaling on the host.

In Zombies, spawn as an infected player with the Climbing Claw. The Hold
hint should disappear after three seconds or when you use the claw. Check
that landing and closing the shop leave it hidden until the next spawn.
Check a second player's binding and the Tentacles replacement. At the end
of a round, the winner and countdown should cover the dividers, even with
the scoreboard button held. Check three players as well as two and four,
since the empty fourth viewport also shares the result banner.

Try using the claw again during cooldown on both the host and a guest.
The event should appear below the round timer and above the player name
and health. Check the longer airborne warning with one survivor left.
The directions and warning should wrap separately. Check both sides of
Player 3's view for clipping, then try a field radio and check that a
pilot's fuel timer stays beside the name and clear of event text.
