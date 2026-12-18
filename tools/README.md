# Tools

Helper scripts can be added here for:

- library import helpers
- cache maintenance
- diagnostics export

## Local menu previews

Render representative menus at the native 240×240 resolution without the Pi:

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --target ui_preview -j2
./build/ui_preview /tmp/gamebird-ui
```

The output contains PPM images for browsing, settings, tools, details, progress,
and all Wi-Fi views. Fixtures use sample data and do not change saved settings.

Menus share `src/ui/widgets/chrome.h` for title bars, keycaps, highlights and
progress bars. The previews show settled frames. Run
`ctest --test-dir build -R menu_feedback_test --output-on-failure` to check
intermediate frames, rapid transitions, sound envelopes and the SDL dummy
audio device. Nest retains its dark background for long-form reading.

To render the new Continue, game menu, and system menu using the actual shell
router and an isolated fixture catalog, build with tests enabled and run:

```sh
./build/shell_flow_test /tmp/gamebird-play-previews
```

This also checks navigation and selection restoration; it does not launch games
or access the Pi. `play_session_test` covers save promotion and backups, while
`gblaunch_session_test` exercises the real helper with a simulated RetroArch
process (requires Python 3).

`./build/nest_ui_test /tmp/gamebird-nest-previews` renders the native Nest
screens from local fixtures and checks browsing, filtering, PIN locking,
ratings, installation progress, and back navigation without a network request.
`nest_service_test` and `nest_package_test` exercise package integrity,
manifest validation, safe extraction, rollback, direct Python/native launch,
persistent saves, launch diagnostics, and shell library integration. With
services enabled, `nest_package_test` runs fixture games through the real
`gblaunch` helper. See `docs/nest-packages.md` for the download ZIP format.

See [Handheld performance](handheld/README.md) for the passive controller
probe, isolated service checks, and reversible 240×240 SPI menu replay.
