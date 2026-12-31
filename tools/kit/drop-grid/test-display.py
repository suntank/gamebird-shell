"""Run the installed entry point, then check text, guidance and focus at both sizes."""
import argparse
import json
import math
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch

os.environ.update(SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy",
                  PYGAME_HIDE_SUPPORT_PROMPT="1")
sys.dont_write_bytecode = True

parser = argparse.ArgumentParser()
parser.add_argument("game", type=Path)
parser.add_argument("output", type=Path)
args = parser.parse_args()
game = args.game.resolve()
output = args.output.resolve()
output.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(game))

import pygame
from main import DropGrid, ACHIEVEMENTS, ACHIEVEMENTS_PER_PAGE, HELP_PAGES

with tempfile.TemporaryDirectory() as temp:
    manifest = json.loads((game / "game.json").read_text())
    command = [sys.executable, "-B", manifest["entrypoint"], *manifest["args"], "--frames", "5"]
    subprocess.run(command, cwd=game, env=dict(os.environ, GAMEBIRD_SAVE_DIR=temp),
                   check=True, timeout=30)
    with patch("pygame.joystick.get_count", return_value=0):
        app = DropGrid(save_dir=temp)
    assert len(app.sounds) == 8
    print("Ran fullscreen launcher with temporary saves and loaded all 8 effects")
    draw_text = app.text
    labels = []

    def checked(text, x, y, size=15, color=None, bold=False, align="left", width=None):
        text = str(text)
        font = app.font(size, bold)
        assert not width or font.size(text)[0] <= width, (app.state, text, width)
        assert "…" not in text, (app.state, text)
        rect = draw_text(text, x, y, size, color or (244, 250, 255), bold, align, width)
        assert app.canvas.get_rect().contains(rect), (app.state, text)
        ink = font.render(text, True, "white").get_bounding_rect().move(rect.topleft)
        for other, name in labels:
            assert not ink.colliderect(other), (app.state, text, name)
        labels.append((ink, text))
        return rect

    app.text = checked
    app.profile.records["marathon"] = [
        dict(name="AAA", level=1, score=i * 10576, lines=i * 4) for i in range(10, 0, -1)
    ]
    pages = {"records": 2, "help": len(HELP_PAGES),
             "achievements": math.ceil(len(ACHIEVEMENTS) / ACHIEVEMENTS_PER_PAGE)}
    for size in [(240, 240), (1280, 720)]:
        app.screen = pygame.display.set_mode(size)
        frames = 0
        for mode in ("marathon", "sprint", "battle"):
            app.start(mode, seed=31)
            for board in app.boards:
                board.score = 1_000_000
                board.held = "S"
                board.level = 20
                board.elapsed = 6_500_000
            states = ["playing", "result", "paused"]
            if mode == "marathon":
                states += ["menu", "solo", "lobby", "settings", "help",
                           "name", "records", "achievements"]
            for state in states:
                app.go(state)
                for i in range(len(app.menu_options()) or pages.get(state, 1)):
                    if app.menu_options():
                        app.selection = i
                    else:
                        app.page = i
                    labels.clear()
                    app.draw()
                    frames += 1
                    if app.menu_options():
                        focus = next(rect for rect, index in app.mouse_targets if index == i)
                        assert any(focus.contains(ink) for ink, _ in labels)
                    if state == "menu" and not i:
                        pygame.image.save(app.screen, output / f"menu-{size[0]}x{size[1]}.png")
        print(f"{size[0]}x{size[1]} passed {frames} screens with no overlaps or truncated text")
    app.leave_network()
    pygame.quit()
