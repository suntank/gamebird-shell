# Game Bird RC6 spare-card emulator trial

This local test adds three entries under **Browse Games → GAMEBIRD** on a spare RC6 card. It leaves the normal emulators and configuration installed. No image download, flash or SSH is required.

| Entry | Super Nintendo | PlayStation | Nintendo 64 |
| --- | --- | --- | --- |
| **Test A RC6** | Original bsnes | Standard digital, adaptive frame skip | Original controls |
| **Test B Emulators** | Beetle Supafaust | DualShock, adaptive frame skip | Fast Mode requested for all titles, stick-only D-pad, rear R sends Z |
| **Test C Alternate** | bsnes with the copier-header fix | DualShock, frame skip off, handheld motion fix | Outside this test |

Start with **B** for SNES and N64. Use **C** for PlayStation or if a SNES game needs a chip that Supafaust lacks. Use **A** for a PS1 game that requires an ordinary digital pad. Each entry opens a private system selector. Only consoles with games appear.

## Install on a spare card

1. Shut down the spare RC6 handheld cleanly. Mount its **GAMEBIRD-DATA** partition on a Linux PC. Leave the personal and older cards out. Use an ordinary desktop account with UID 1000, which owns the files on the kit. No sudo is needed.
2. Keep your own games in the normal folders on that spare card under `gamebird-shell/roms/snes`, `psx` and `n64`. No games, manufacturer BIOS files or existing save data are in this package.
3. Open a terminal in the extracted test folder and run the command below. Adjust the mount path if the file manager used another name.

```sh
card="/media/$USER/GAMEBIRD-DATA"
python3 install.py install "$card"
```

The installer checks stock files and refuses an existing test installation. Eject safely and boot the spare card. Give the library scan a few seconds or use **Tools → Rescan Library**. The test app starts a separate shell restricted to the game browser and uses a private catalog, preferences snapshot, options, saves and states for each visit. Starting another visit creates a new scratch profile. Start from the beginning for each comparison. Save states from one core may be incompatible with another. The parent shell can record the three app visits in its own catalog and recent history as usual.

## Handheld checks

- Launch through **Browse Games → GAMEBIRD → Test B Emulators → Play**. In the private selector pick the system, game and **Play test**. Hold Select and press Start to leave a game. Press B back through the game menu and list, then B at Systems to leave the trial. **Leave test** in the game menu also returns to the parent shell.
- **SNES** — Open the original Aladdin ZIP in B and C. Check for a moving title screen, music and playable controls. Unzipping or renaming should be unnecessary. For Axelay, compare the same first minute of stage one in A, B and C. Use one game per ZIP, stored or deflated. The alternate bsnes also covers chips such as OBC1 and SPC7110.
- **PS1** — Use the same Crash Bandicoot disc and BIOS setup. Compare the same 60 seconds of movement in B, then C. Repeat C then B, using the same power and display and avoiding pauses, fast-forward and rewind. Note whether music breaks up or movement lags. Both use native resolution. C disables adaptive frame skipping and retains the 64 ms audio setting. On the built-in screen C forwards every new picture and only one in twelve consecutive repeat requests. HDMI keeps all repeats. In titles that leave DualShock in digital mode, hold **L + R**, tap **Select**, then release to toggle analog mode. A uses a digital controller for compatibility.
- **N64** — At B’s system selector press the rear right shoulder once so the test records its button code. In a game verify straight movement, four diagonals, release to center, and Z alone on that right shoulder. Check the left shoulder separately. A native external stick should still give partial travel when the external pad is primary. B requests Fast Mode only in its private N64 catalog. Speed varies by title. Only Extreme-G has its custom triangle batching. Compare against A for the automatic RC6 selection.
- If PlayStation is slow on the panel, exit the test before switching to HDMI and repeat the same scene with the same external pad on both runs where possible. Record any controller change. The display and physical sound still need a handheld check.

## Results and rollback

Shut down and remount the **spare** data partition on the PC. In the extracted test folder run the following commands. The first prints a summary. The second archives all three apps and the private trial data outside scanned directories, preserving the scratch saves. Only run the second when done testing.

```sh
card="/media/$USER/GAMEBIRD-DATA"
python3 report.py "$card"
python3 install.py rollback "$card"
```

The summary lists sessions and launches in order, without game names. Keep a note of the order played. Share the summary and observations, keeping the private trial directory on the card. It includes a local catalog, input preferences and scratch saves. Timings are collected only for SNES and PS1. For PlayStation, `prefer_new_pictures` indicates that the launcher selected the handheld motion fix. `speed_pct` compares emulated time to elapsed time. Near 100 is the target. Check gaps in picture submissions, EGL swaps, display flips and ALSA writes separately. `av_observed` requires successful ALSA, EGL and KMS events. An unavailable sensor or an incomplete trace is inconclusive. Technical details are in [the probe notes](measure/README.md).

The added paths under `gamebird-shell` are `apps/Test A RC6.sh`, `apps/Test B Emulators.sh`, `apps/Test C Alternate.sh` and `data/emulator-trial/`. After rollback the backup is in `.retired-emulator-trial-*` and the scanner hides missing entries on the next scan. If a test launcher has changed, rollback stops before moving anything.
