# Drop Grid for RC5

This patch applies only to the bundled copy. It keeps the RC4 game rules, input handling, network code, save format, launcher and all eight sound effects. Drop Grid has no music.

Run from the shell repository with an extracted RC4 game directory and an empty output path. The test interpreter needs Pygame 2.6.1 and DejaVu Sans.

```sh
tools/kit/drop-grid/stage.sh "$RC4_GAME" build/drop-grid-rebuild
PYTHONDONTWRITEBYTECODE=1 PYTHONPATH=build/drop-grid-rebuild python3 "$DROP_GRID_REPO/tests/test_app.py" -v
python3 tools/kit/drop-grid/test-display.py build/drop-grid-rebuild build/drop-grid-previews
```

Stage the resulting game directory as the preinstalled Drop Grid. The staging script checks the RC4 file hashes and the resulting main.py hash. The display test launches the actual manifest command with a frame limit and temporary save directory. It uses SDL dummy video and audio to exercise the menu, game modes, pause and result screens, all guide and achievement pages, and both leaderboard modes at 240×240 and 1280×720. It checks focus visibility, text bounds and overlapping glyphs, then saves a preview for each display size.
