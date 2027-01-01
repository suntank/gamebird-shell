# GameBird Shell

GameBird Shell is a 240x240 launcher UI for Raspberry Pi handheld builds, with Ubuntu-first development ergonomics and Pi-oriented runtime targets.

## Current status

This repository now includes Milestone 7 foundations:

- Fixed internal `240x240` render surface (`RGB565`)
- SDL2 presenter for Ubuntu development
- FBDEV presenter for deterministic `/dev/fb*` output
- EVDEV input backend with basic auto-detection of gamepad event device
- First-time setup on handheld and TV, with replay from Settings
- Gamepad and keyboard navigation
- SQLite catalog with schema init + migrations (`games.is_present`, root health)
- Root-aware incremental scanner that preserves games when storage is unavailable
- `gblibd` scan runner CLI
- Systems picker loaded from SQLite
- Per-system game list loaded from SQLite
- Recent and Favorites library views backed by launch/favorite state
- Game Details screen backed by system and local metadata
- Favorite and visibility choices saved from the game menu
- `gblaunch` helper with template expansion and execve-style launch
- Game menu with launch, resume and per-game options
- `last_played` timestamp update after launched process exits
- Background job queue in SQLite (`jobs` table + status transitions)
- `gblibd` worker modes: `--jobs-once` and `--daemon`
- Implemented job types: `scan`, `identify`, `scrape`, `download_art`, and `build_thumb`
- Local heuristic metadata provider populating `game_metadata`
- Runtime settings persistence (`show_diagnostics`, `show_hidden_games`)
- Settings with a save shortcut and a configurable screensaver
- Tools for updates, wireless devices, input, network access, RetroArch,
  library maintenance, diagnostics and the local console
- Native Game Bird Nest store, integrated into the Start menu (no Python or
  Pygame needed for Nest)

## Build (Ubuntu)

```bash
sudo apt-get install -y build-essential cmake pkg-config libsdl2-dev libpng-dev libjpeg-dev libcurl4-openssl-dev libssl-dev libarchive-dev ca-certificates
cmake -S . -B build -G "Unix Makefiles"
cmake --build build -j
```

## Run

```bash
./build/gbshell --presenter sdl --db ./data/catalog.db --defaults ./config/defaults.json --systems-dir ./config/systems.d --settings ./config/user_settings.json --scale 3
```

### Menu controls

| Button | Keyboard | Action |
| --- | --- | --- |
| D-pad | Arrow keys | Move the selection |
| A | D | Choose the highlighted item |
| B | S | Go back |
| X / Y | W / A | Use the shortcuts shown on screen |
| Start | Enter | Open the game or system menu, or return to Home from Settings and Tools |
| Select | Shift | Open Systems while browsing |

On the handheld, hold **Start** for about a second to show battery and
volume, then press **Up** or **Down** to adjust volume. **Esc** goes back
on the handheld and quits the SDL desktop preview.

Open **Tools → Input Setup** to configure a controller. **A** starts
remapping, **Y** opens the live input test and **X** clears the active
profile. In the test, press each control to mark it, including **B**.
Press **Select** to return to Input Setup, then **B** to return to Tools.
**Tools → Bluetooth Pads** switches Bluetooth controller input between
**AUTO** and **OFF**.

### TV mode and USB controllers

Connect HDMI at a menu with the TV on the correct input. The shell waits
for the display to be ready before switching. If you connect or disconnect
HDMI during a game, the switch waits until you return to the shell. The
handheld buttons turn off in TV mode. You can plug in a USB pad before or
after connecting HDMI. The controller reminder disappears when the shell
detects a controller or after three seconds.

For a USB SNES-style pad, open **Tools → Input Setup** with that pad.
Press and release **A**, then tap the four directions and eight buttons
as prompted. After **A** and **B**, hold a button for one second and
release to skip an optional control. Hold a button for three seconds and
release to cancel. The shell saves the layout after the last step and
uses it for that controller in RetroArch. Use **Y** in Input Setup to
check the layout.

### First-time setup

On the first Game Bird boot, choose **Get started** or press **B** to skip.
Setup walks through Wi-Fi, the time zone, the network name and the optional
Nest family filter. Each step has a way to continue without changes. Press
**B** to go back or **Start** on a step to leave setup. Open **Settings →
First-time setup** at any time to run it again. The last page offers Home
and Nest. Replays return to Settings unless you choose Nest.

- Choose a Wi-Fi network. For a protected network, press **A** to type
  letters, **Y** to delete and **X** to join. Once your network connects,
  setup shows a confirmation and moves to the time zone. If joining fails,
  choose the network again to retry. Press **B** from the Wi-Fi overview
  to return to setup. A submitted connection can finish in the background.
  **Tools → Wi-Fi** stays on the Wi-Fi screen until you go back.
- Open **Set Wi-Fi country** and choose the country where you are using the
  handheld. The list starts on your current region or **US  United States**
  on a fresh card. Up and Down move one row, Left and Right move a page,
  and **A** saves the selection. For manual entry press **X**, type the
  two letters with **A**, and press **X** to save. **B** backs out.
- Select a region and city, or UTC. Left and Right jump a page. Use **X**
  to save a new device name and **Y** to delete a letter.
- The Nest PIN hides mature titles in Nest. It does not restrict local ROMs,
  system tools or administrator access. Leaving the filter page relocks Nest.
- The handheld and TV framebuffer launcher read `setup-v1` beside the catalog.
  It stores only the last step, `done` or `skipped`. SDL starts on Home.
  A manual replay leaves the original completion marker in place.

### Copy games over Wi-Fi

On a trusted Wi-Fi network, open **Tools → Network Access** and select
**Samba ROM share**. Press **A** and review the access prompt.

- Press **X** to enable sharing with a generated password. Type both lines
  together, including all digits and symbols. The words are lowercase. Save
  it now. **X** restarts the five-minute timer and **B** hides it for good.
- Press **Y** instead to enter your own 10–64 character password. Use the
  D-pad and **A** to type, **Select** to switch pages, **Y** to delete,
  **Start** to show or hide, **X** to save and **B** to cancel. An attached
  keyboard uses the US layout. Press **Tab** to check the entry, **Enter**
  to save or **Esc** to cancel. Spaces are fine between characters.

**Local OK** means the handheld successfully signed in to its own share.
Use the displayed address and the username `gamebird` on your computer.

- In Windows File Explorer, enter `\\<ip>\GameBird` in the address bar.
- In Finder's Connect to Server or a Linux file manager, use `smb://<ip>/GameBird`.

If the computer reuses an old login, finish copying, disconnect from the
share and remove only the saved credential for this address. In Windows,
choose **Use a different account** if prompted. A hidden password cannot be
retrieved. Press **Y** on the service to replace it.

Copy your game files to the correct system folder, such as `n64`, `snes`
or `psx`. Choose **Tools → Rescan Library** when copying is finished.
Install Game Bird titles through Nest to keep them connected to the store.

**SSH admin login** is a separate option in Network Access. It grants
administrator access on the kit. Use `ssh gamebird@<ip>` with the separate
password generated or entered for SSH. Both services start off and remember
the owner's choice across restarts. **X** refreshes the address and service
state. **Y** starts a password change. To turn a service off, press **A**
and confirm with **X**. Finish transfers and log out before turning access off.

See [installation and hardware checks](docs/setup.md) for the required system files.

### Settings and menu effects

**Settings → Menu Sounds** and **Settings → Menu Animations** are independent.
Both start on, including for existing settings files. Press **A** to try a
change. Press **X** (the top face button on Game Bird) from any Settings row
or choose **Save Settings**. The confirmation appears below the list and
your cursor stays in place. Press **B** to discard unsaved changes and go back.

**Settings → Screensaver** cycles through one, three, five or ten minutes
and **Off**. The default is three minutes of inactivity in the handheld
menus or Nest. The display sleeps after ten minutes total, or eleven
minutes if the screensaver starts at ten. Press a button to wake the
display, then release it before navigating. TV mode stays awake.
When the optional Tweetrix V2 movie is absent, Settings shows **Screen sleep**
instead. The panel still sleeps at ten minutes.

Repeated directions cycle through three pitches. Adding a favorite gives
you a brief burst of gold stars. On Home, the bird occasionally blinks and
flutters after eight seconds without input. Game launches zoom the cover
or a Game Bird cartridge into view, with a short jingle when sound is on.
Disabling animations skips this launch sequence.

The shell uses SDL's default audio device and releases it before launching
a game or RetroArch. The menus still work if audio is unavailable. Movement
responds to new input from the current visible position. Frames follow
20 ms deadlines and skip missed frames. The display can combine updates,
so this timing does not guarantee a particular refresh rate. The shell
stops redrawing between animations.

### Game Bird Nest

**Game Bird Nest** is the first entry in the Start/main menu. It runs inside
`gbshell` using the same display, theme, and controller mappings. Browse the
catalog, view game details, install or update games, manage installed games and
ratings, filter by tags/rating, set child-mode PIN protection, or request a
developer linking code. B returns through Nest's screens and from its home
returns to the shell. Opening and closing Nest does not restart the display or
reboot the device. Network and package operations run on a background worker.

Nest is laid out for the 240×240 handheld screen. Browse and Installed show one
game at a time with large cover art; Up/Down moves between games. X opens the
full-art viewer from Browse, and Select opens it from a game's details.
Left/Right cycles the cover and screenshots; B returns to the same game.
Details starts with artwork, then Down opens larger, scrolling description and
release notes (Up returns to the cover). Home and filter menus use large scrolling
rows, and progress, errors, PIN entry and ratings use the same readable text.

Nest uses the existing Worker API and CDN. It caches catalog data for offline
browsing and checks package size and SHA-256 before installing. Updates stage
and verify their contents before replacing an installed game. Game payloads
live under `nest/games/<store-slug>` beside the catalog database; one `.gbgame`
data record per game is placed in the configured `apps` library root. Installs and removals refresh the
shell catalog immediately. Games appear in the **GAMEBIRD** system, and Play
from Nest uses the normal shell launch lifecycle. Downloaded games may have
their own runtime requirements, including Python; Nest itself has none.

Packages require a root-level `game.json` declaring format 1, a `python3` or
`native` runtime, a relative entrypoint, and optional arguments. GameBird runs
the entrypoint directly with the package as its working directory. Games use
`GAMEBIRD_SAVE_DIR` for persistent progress; saves survive updates and removal.
The latest launch log is kept in `nest/logs/<store-slug>.log`. See
[Nest package instructions](docs/nest-packages.md) for the exact ZIP layout,
manifest, Python save example, and Cloudflare metadata changes.

Settings are read from `nest.json` beside `--settings`, or a file selected with
`--nest-config`. The bundled file supplies the production API/CDN URLs and
timeout. Optional `data_dir`, `games_dir`, and `launchers_dir` override storage
locations. Keep payloads outside scanned library roots and launchers inside a
configured root. The default data/apps locations are already persistent on
the protected Pi image. The updater installs the native libraries when needed.

On first use, Nest imports the previous `~/gamebird/store` registry, catalog,
ratings, and parental PIN without replacing existing native data. Existing
game payloads remain in `~/gamebird/games`. Script-only games must be replaced
with the new `game.json` packages before they can launch from Nest. For an image migrated from another Linux account, set
`legacy_data_dir` and `legacy_games_dir` in `nest.json` to those original
directories before first opening Nest. Keep the old store and game
directories until migration has been checked on the device.

### Continue playing

The shell opens on Home, with the last visible, present game featured above
**Continue playing**. Press A to open its game menu, then A again to Resume
when a matching Continue save exists. First-time games offer **Play**. Games
with a Continue save also offer **Start fresh**, which boots normally without
loading the automatic state; ordinary in-game battery/memory-card saves are
not erased.

On any game, A or Start opens the same menu: Play/Resume, Start fresh,
Resume previous save (when available), Game details, Add/remove favorite,
Hide/unhide game, Launch options, and Main menu. B returns to the screen that
opened the menu. The old X/Y/R shortcuts for game actions are replaced by
these labeled actions.

System and game selection, plus per-system/Recent/Favorites game positions,
are stored by catalog ID in `browse-state` next to the catalog database.
**Browse games** returns to the last browsing view. Background rescans retain
selection when titles are inserted or reordered. Navigation persistence is
separate from settings, so it does not save uncommitted settings edits.

RetroArch launches use a private Continue state location under
`continue/` next to the catalog database. On a normal emulator exit, supported
cores write an automatic state. The helper promotes a newly written, nonempty
state only after a successful exit and retains the previous state as a backup.
The game menu confirms **Progress saved - ready to resume** after promotion;
unsupported cores or unsuccessful saves report that no new Resume save was
created. A failed launch or crash preserves the existing Continue states.

Continue states are tied to the ROM and core file identities; replacing a ROM
or updating/changing a core makes old Continue states unavailable rather than
loading them into a potentially incompatible core. Existing states are kept
on disk. Normal sessions leave `savefile_directory` unchanged.
[N64 Fast Mode](tools/n64/README.md) runs automatically for the supported
big-endian US revision 0 releases of Extreme-G and Super Smash Bros. when
their respective optimizations are installed. Each profile has separate SRAM
and Continue slots. Other games use the configured core. To use stock saves,
select `mupen64plus_libretro.so` explicitly in **Launch options**.
See the [Pi benchmark results](tools/n64/results.md) for audio limitations.

The launcher owns the automatic-state directory and disables RetroArch's additional
per-core/game `.cfg` auto-overrides so they cannot redirect these states;
use the shell's **Launch options** for core and configuration overrides.
Numbered manual state slots created during managed sessions are retained
separately under `manual/`; pre-existing states in other RetroArch directories
are not imported. This provides
save-and-resume on deliberate exit, not suspend-to-RAM or protection against
cutting power during gameplay.

For helper use: `gblaunch --db <catalog> --game-id <id> --resume`,
`--resume-backup`, or `--fresh` (the default). `--dry-run` validates and shows
the base launch command without creating a play session or changing saves.

Pi framebuffer mode:

```bash
sudo ./build/gbshell --presenter fbdev --fbdev /dev/fb1 --input-evdev auto
```

`config/retroarch-gamebird.cfg` enables threaded video intentionally. On the
GameBird's SPI-connected 240x240 panel, scanout is slower than the SNES refresh
rate; keeping presentation on a video thread prevents panel transfers from
slowing the emulation and audio run loop.

While a RetroArch game is running, hold **Select** and press **Start** to exit
back to GameBird Shell and create a Continue save when the core supports it.

Or pin input device explicitly:

```bash
sudo ./build/gbshell --presenter fbdev --fbdev /dev/fb1 --input-evdev /dev/input/event2
```

## Early boot screen

The supplied Game Bird artwork in `assets/ui/splash.png` is also installed as
a small preconverted boot image. A standalone `gbsplash` program draws it from
the initramfs as soon as the SPI panel is available, before normal system
services, networking, library loading, or GameBird Shell. It leaves the frame
displayed until the launcher draws its first menu, with no minimum splash time.

The protected system updater builds and installs the splash with shell updates.
For a manual installation on the handheld, build only the small renderer and
then run its installer:

```bash
cmake -S . -B build-splash -DGBSHELL_SPLASH_ONLY=ON -DBUILD_TESTING=OFF
cmake --build build-splash --target gbsplash -j2
sudo ./scripts/install-boot-splash.sh --build-dir ./build-splash
sudo reboot
```

The installer handles the protected root and firmware mounts, includes the
panel's actual drivers and initialization firmware, and verifies the generated
initramfs before activating boot settings. It does not reboot automatically.
The splash is optional at runtime: missing hardware or a failed draw does not
stop the rest of boot. Both launcher services start without waiting for Wi-Fi.
The launcher and TV manager select displays by hardware identity so that
initializing the handheld screen earlier does not redirect HDMI output.

See [boot splash installation and recovery](docs/boot-splash.md) for verification,
removal, artwork regeneration, and cold-boot timing checks. Actual first-pixel
time and the transition to the launcher require a test on the handheld.

## Waveshare GamePi13 controls

The handheld's twelve active-low GPIO switches are described by
`hardware/gamepi13/gamebird-controls-overlay.dts`. The overlay uses Linux's
in-tree `gpio-keys` driver and exposes one input device named
`GameBird Controls`; no `mk_arcade_joystick_rpi` module or background polling
service is required. Its BCM pin map follows the GamePi13 board specification:

```text
Up 5    Down 6    Left 16   Right 13
A 21    B 20      X 15      Y 12
L 23    R 14      Start 26  Select 19
```

GPIO 18 remains dedicated to PWM audio, GPIO 25/27 to display DC/reset, and
SPI0 to the display. Install the overlay on the Pi with:

```bash
sudo ./scripts/install-gamepi13-controls.sh
sudo reboot
```

The installer temporarily remounts the protected firmware partition writable,
compiles and validates the overlay, enables it in `config.txt`, installs the
matching RetroArch controller profile, syncs the changes, and restores the
read-only firmware mount before returning.

The SPI panel is a permanent appliance display rather than a desktop seat
device. Install the matching access rule so opening and closing SSH sessions
cannot cause logind to revoke RetroArch's access to the panel DRM device:

```bash
sudo ./scripts/install-panel-access-rule.sh
```

## Battery status (INA219)

The framebuffer shell reads the existing INA219 battery monitor directly over
I²C; no Python overlay process is required. Hold the physical `Start` button
for about 0.85 seconds to show voltage, charge/discharge state, a battery
gauge, and the current volume. While holding Start, use D-pad Up/Down to
change the ALSA PCM volume in 5% steps. This shortcut works in the handheld
menu, RetroArch and native games launched through GameBird, including Plastic
Platoon. Native games receive the button presses too and do not show the
RetroArch volume message. Each change saves the mixer percentage to
`data/volume` for the next boot, even if you power off during a game.
TV Mode keeps RetroArch's separate HDMI volume controls.
Releasing Start hides the held panel.
When charging begins, the battery gauge appears briefly; at 20% or lower it is
red, and below 5% it flashes until charging resumes. The default is the
original monitor address `0x43` on `/dev/i2c-1`:

```bash
./build/gbshell --presenter fbdev --battery-i2c /dev/i2c-1 --battery-address 0x43
```

When the monitor or battery is disconnected, the hold panel displays `BAT N/A`
and the launcher continues normally. It performs no automatic shutdown or
battery-management write. Use `--battery-disabled` to turn the probe off
entirely.

Run a library scan:

```bash
./build/gblibd --db ./data/catalog.db --defaults ./config/defaults.json --systems-dir ./config/systems.d
```

Queue and process milestone-6 background jobs once:

```bash
./build/gblibd --jobs-once --enqueue-default --db ./data/catalog.db --defaults ./config/defaults.json --systems-dir ./config/systems.d
```

Run persistent daemon worker loop:

```bash
./build/gblibd --daemon --db ./data/catalog.db --defaults ./config/defaults.json --systems-dir ./config/systems.d
```

`config/defaults.json` is Ubuntu-dev oriented (`./roms`, `./apps`).
For Pi deployment, use `config/defaults.pi.json` or set explicit roots.

Override roots from CLI:

```bash
./build/gblibd --db ./data/catalog.db --systems-dir ./config/systems.d --root /roms --root /apps
```

Each configured root has persistent health (`ok`, `unavailable`, or `error`) and
a storage-device identity. Only a complete scan of a healthy root can mark ROMs
from that root missing. If a drive is unplugged, a mount is absent, permissions
prevent a complete traversal, or a known mount point unexpectedly becomes
empty on another device, existing catalog entries remain available and the
condition is reported as storage offline. A ROM absent from a successfully
scanned root is treated as deleted. Root health appears beside Rescan Library,
in scan logs, and in exported diagnostics.

Browse and launch flow:

1. Run `gblibd` to scan the library.
2. Open **Browse games** from Home and select a system.
3. Choose a game with A, then select Play or Resume.
4. Use the game menu for details, favorites, hiding, or launch options.
5. Recent and Favorites use the same game menu and navigation as system browsing.

## Local artwork

GameBird Shell supports offline PNG box art without requiring a scraping account.
The library scan automatically pairs a Nest launcher such as
`apps/nest-drop-grid.gbgame` with `apps/nest-drop-grid.png` on first boot.
This also fills missing covers on a rescan and preserves custom artwork.

Place a cover in either of these locations, then choose **Tools → Refresh
Artwork** (or run the command below):

```text
data/artwork/<system-id>/<rom-file-stem>.png
<same-directory-as-rom>/<rom-file-stem>.png
```

For example, Super Metroid can use
`data/artwork/snes/Super Metroid (JU) [!].png`. Details will render the cover
inside its 60×60 artwork panel, aspect-fit it, and keep a small RGB565 cache so
the SPI display is not repeatedly decoding files. Missing, malformed, or very
large images safely fall back to `NO ART`.

The Systems screen shows only consoles with at least one present game visible
under the current **Show hidden games** setting. Adding the first game brings
its console into view after scanning. Empty directories and saves stay out of
the list. Copy single-game archives into a named system folder. A loose ZIP,
7z or BIN file at the share root does not identify a console.

The kit supports GB, GBC, GBA, NES and Genesis cartridges alongside SNES, N64
and PlayStation. See the [folder, control and scaling guide](tools/kit/RC1-update.md#using-the-library)
and [source and licenses](docs/third-party/cartridge-cores.md).

**Browse Games** always opens Systems, even after a restart or a visit to
Favorites or Recent. Each list remembers its selected game. Press **A** to
open a system, **Up** or **Down** to cycle through games and **Left** or
**Right** to switch systems. The titles below the cover show the previous
game, the selection and the next game, wrapping at either end. Press **A**
or **Start** to open the game menu. Choose **Launch options** there to
adjust settings for that game.

The kit includes eight [original console illustrations](assets/system-art/SOURCE.md)
and uses the original Tweetrix sprite for Game Bird. The shell draws the
system names as text. To customize an icon or label independently, place a
PNG in the `system-art` directory beside your catalog.

```text
data/system-art/<system-id>-icon.png
data/system-art/<system-id>-logo.png
```

For example, `data/system-art/gbc-icon.png` replaces only the Game Boy Color
illustration. The shell trims transparent padding, preserves transparency
and fits the artwork to the screen. Remove the custom file to restore the
default.

### Scraping box art and metadata

Open **Settings**, leave **Scraper: LIBRETRO** selected, and choose **Scrape
Library Now**. The account-free provider searches Libretro's thumbnail catalog,
normalizes common dump tags such as `(JU) [!]`, and downloads only confident
matches. It also imports available release year, genre, developer, publisher,
and player-count fields from the matching Libretro database record. Downloads
are written to the persistent `data/artwork/<system-id>/` tree and indexed in
the catalog. Existing artwork is preserved unless **Replace Existing Art** is
enabled.

The first pass supports SNES, NES, Game Boy, Game Boy Color, Game Boy Advance,
Mega Drive/Genesis, Master System, Game Gear, Nintendo 64, PlayStation, and
Atari 2600 system IDs. Unsupported systems and executable apps are skipped.

To use a different artwork root from the command line:

```bash
./build/gblibd --jobs-once --enqueue-artwork --artwork-dir /roms/artwork \
  --db ./data/catalog.db --defaults ./config/defaults.json --systems-dir ./config/systems.d
```

`gblaunch` can be called directly:

```bash
./build/gblaunch --db ./data/catalog.db --game-id 1
```

Dry-run (show expanded argv only):

```bash
./build/gblaunch --db ./data/catalog.db --game-id 1 --dry-run
```

Show the effective core, its source, and appended configuration:

```bash
./build/gblaunch --db ./data/catalog.db --game-id 1 --show-effective --dry-run
```

Validate every present game without launching anything:

```bash
./build/gblaunch --db ./data/catalog.db --validate-all
```

Validation checks the executable, ROM/app, libretro core, appended config files,
unresolved template variables, and orphaned database overrides. A core override
that differs from the system definition is reported as a warning so an old but
otherwise valid override cannot silently change emulators again. Missing launch
files are errors and produce a non-zero exit status.
Normal launches run the same checks, log the effective configuration, and stop
before starting RetroArch when required launch files are invalid.

The launch template in each `config/systems.d/*.json` file is the authoritative
system default. In the shell, press Start on a system or game and select
**Launch options**; the bottom of that screen shows the currently effective core,
whether it came from the definition/system/game override, and the active config.

Input profiles created in GameBird Shell are also exported to
`config/retroarch-input-gamebird.cfg`. RetroArch loads this generated file after
the base GameBird config, so the same keyboard, button, hat, and axis mappings
are used in games. The shell discovers the active Linux joystick index at
runtime, releases device grabs while RetroArch runs, and reacquires or
rediscovers controllers when returning. In `auto` evdev mode, USB and Bluetooth
gamepads are rescanned periodically, so disconnecting and reconnecting a pad no
longer exits the shell.

The built-in GamePi13 controller also has a RetroArch auto-configuration profile
at `config/retroarch-autoconfig/linuxraw/GameBird Controls.cfg`. Install it in
`~/.config/retroarch/autoconfig/linuxraw/` on the handheld so RetroArch recognizes
the pad and does not fall back to an unconfigured-device warning.

For Nintendo 64 games, the built-in D-pad also moves the analog stick at full
tilt. Press two directions together to move diagonally. The shell uses your
saved D-pad layout and keeps any explicit left-stick bindings. External
controllers keep their own mappings.

Run the automated tests with `ctest --test-dir build --output-on-failure`. On a
Linux device with `/dev/uinput`, the unplug/replug path also has a root-only
integration probe:

```bash
sudo ./build/evdev_hotplug_integration
```

## System updater

Install the protected updater on the console with:

```bash
sudo ./scripts/install-updater.sh
```

**Tools -> System Update** shows separate counts for Raspberry Pi OS packages,
the `main` branch of `suntank/gamebird-shell`, and installed Nest games.
The shell checks Nest alongside manual checks and when it sees a new operation
from the system checker shortly after boot and every six hours. Checks can
trigger an update notice. Installation always requires a button press.

Press **A** to install the available updates. When both system and game updates
are ready, **Y** installs only the system updates. **X** refreshes an existing
offer. Use **Nest -> Game updates** to choose individual games or migrate
legacy games. System Update checks versioned format 1 packages by store slug
and respects the family filter. A dash in the games count means the check
hasn't completed successfully.

The shell updates games as the player using Nest's normal verification,
rollback and save directories. Game-only updates need no reboot. For combined
updates, games finish before the privileged system installer starts. If a
game fails, successful installs stay in place and the shell pauses before
the system step. Retry with **A**, refresh with **X** if a release changed,
or use **Y** to proceed with the system updates alone.

On an OverlayFS console, installation uses `overlayroot-chroot` to update the
protected lower root and binds the protected firmware and persistent `/data`
mounts into that environment. The live read-only arrangement is restored and
the console reboots after a successful install. Package lists, progress state,
and logs are kept under `/data/gamebird-update`. Keep power connected
throughout an installation. Kit consoles with `/etc/gamebird/kit` require
a kit-compatible shell installer and omit the noncommercial Pixel TFT artwork.
The optional Samba configuration requires authentication and exposes only
the ROM directory. Leave the service disabled on a shipping image.

The checker timer is enabled on both the live and protected roots so it remains
active after reboot. Progress records include the boot ID; the screen discards
busy states from a previous boot instead of remaining stuck on `REBOOTING`.
To repair an older console showing that stale status, run the installer above
and then `sudo systemctl start gamebird-update-check.service` to refresh it.
Protected-root installs temporarily use the live DNS resolver file so package
downloads follow the current network instead of stale image settings.

The update screen shows **Running** (the commit embedded in the open shell),
**Installed** (the verified binaries on disk), and **Latest** (the commit offered
by the update channel). `./build/gbshell --version` prints the full running build
commit without opening the UI. Builds made outside Git can supply
`-DGBSHELL_BUILD_COMMIT=<full-commit>` to CMake; otherwise their version is unknown.
Diagnostics exports include these same version identifiers.

Pressing A immediately shows a working screen before starting a check or
installation. Service startup runs in the background, and a moving indicator
remains visible during long downloads and builds. Library tools, scrape setup,
Wi-Fi, Bluetooth, and launch actions also present their pending state before
running commands or jobs.

An installation must finish without errors and verify the protected-root
binaries before requesting a reboot. It records the expected commit, then
checks the installed payload after restart, even when offline. A lost or altered
payload reports **Shell update did not survive restart** instead of silently
offering the same update again. A failed reboot offers **A:Restart** without
rebuilding. Timestamped stages and command output remain in
`/data/gamebird-update/update.log`.

Pre-kit consoles without the downloaded installer handoff need the repaired
updater installed once from an updated copy
of this repository using `sudo ./scripts/install-updater.sh`. That installs the
updater into both roots; it does not build the shell or mark the checkout's
commit as installed. Then check/install through the update screen. An older
unverified shell may show **Installed: Unknown** until its first verified update.

### Upgrading RC1 through RC7 cards

On an existing factory kit, connect power and Wi-Fi and open **Tools → System
Update**. Refresh with **X** if the offer predates the new release. **A**
installs the offered games and system software. Use **Nest → Game updates**
to check for Plastic Platoon Demo 0.1.1 separately. Existing save directories
stay in place. A shell update alone never replaces an installed game.

The installer checks for missing components before changing profiles. Older
cards may download an additional 77 MB for the cores, sources, art and idle
animation. Leave extra space for OS packages and the local shell build.
Keep power connected through the automatic restart. If a core was locally
modified, the installer stops and identifies the conflict in the update log.
It preserves customized emulator profiles. Use Launch Options to select
bsnes for a save state created with that core. Save states may not work
across cores. Keep a backup of the card before any OS upgrade.

The GitHub repository must be anonymously readable for retail consoles to
discover and download shell builds. Do not ship a reusable private-repository
token in an image: a purchaser can recover it. A private project should instead
publish signed release artifacts through a public, read-only update channel.

### Tools and local console

Open **Tools** and press **A** on a maintenance action. **Export Diagnostics**
writes a report to `--diagnostics-dir` (default `./data`). Settings are
saved to the file specified by `--settings`.

To use the local command line, connect a USB keyboard or pair a Bluetooth
keyboard, choose **Tools → Exit to Console** and press **A** again to
confirm. **B** cancels. On the kit, the console runs as `gamebird` on
`tty1`. Type `exit` and press **Enter** to return to the menu. If the last
keyboard disconnects, the console closes and the menu restarts. Without a
usable keyboard or local text terminal, the normal one-second service
restart still applies.

## Planned next milestones

- Additional account-backed scraping providers and manual match selection
- Thumbnail/image cache execution path in UI
