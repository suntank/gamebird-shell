// Link against the same runtime objects as the trial shell. Replace the physical
// presenter and push buttons only. Exercise the actual router and launcher.
#define main test_original_main
#include "main.cpp"
#undef main
#include <iostream>

int main(int argc, char** argv) {
  if (argc < 3) return 8;
  const std::string system = argv[1], title = argv[2];
  Args args = ParseArgs(argc, argv);
  std::string error;
  LibraryState lib;
  gb::db::Database db;
  if (!db.Open(args.db_path) || !db.InitSchema() ||
      !gb::core::LoadRuntimeSettings(args.settings_path, lib.settings, error)) return 9;
  lib.db_ready = true;
  lib.input_profiles = ParseInputProfiles(lib.settings.input_profiles);
  lib.input_devices.push_back({.name="GameBird Controls", .is_gamepad=true, .joypad_index=-1});
  LoadSystems(db, lib);
  gb::ui::UIState ui;
  OpenSystemSelector(ui, lib);
  using gb::platform::Button;
  auto press = [&](Button button){ HandleButton(button, ui, lib, db, args); };
  for (std::size_t n=0; n<lib.systems.size() && lib.systems[lib.system_selected].id!=system; ++n)
    press(Button::Right);
  press(Button::A);
  if (lib.current_system_id != system || lib.games.empty()) return 10;
  for (std::size_t n=0; n<lib.games.size() && lib.games[lib.game_selected].title!=title; ++n)
    press(Button::Down);
  press(Button::A);
  if (ui.screen != gb::ui::Screen::GameMenu || lib.menu_game.title!=title) {
    for (const auto& game : lib.games) std::cerr << "Available: " << game.title << '\n';
    return 11;
  }
  press(Button::A);
  if (lib.pending_launch_game_id != lib.menu_game.id) return 12;
#ifndef RC6_BASELINE
  PsxPad pad;
  if (!WriteActiveRetroArchInputConfig(args, lib, error, RetroArchInputUse::Game, &pad)) return 13;
  return LaunchGameViaHelper(args, lib.pending_launch_game_id, lib.pending_play_mode, error, pad);
#else
  if (!WriteActiveRetroArchInputConfig(args, lib, error, RetroArchInputUse::Game)) return 13;
  return LaunchGameViaHelper(args, lib.pending_launch_game_id, lib.pending_play_mode, error);
#endif
}
