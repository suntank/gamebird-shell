// Exercise the real shell router with an isolated catalog, without SDL or GPIO.
#define main gamebird_shell_program_main
#include "../src/main.cpp"
#include "../services/gbhud/retroarch_process.h"
#undef main
#include <iostream>
#include <thread>
#include <SDL2/SDL.h>
#include "render/image_cache.h"
#include <unistd.h>

namespace {
int failures = 0;
void Expect(bool condition, const char* message) {
  if (!condition) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
}
void SavePreview(const std::filesystem::path& dir, const char* name,
                 gb::ui::UIState& ui, LibraryState& lib) {
  if (dir.empty()) return;
  std::filesystem::create_directories(dir);
  gb::render::Surface240 surface;
  DrawScreen(surface, ui, gb::render::DefaultTheme(), gb::core::NowMs(), lib);
  std::ofstream out(dir / (std::string(name) + ".ppm"), std::ios::binary);
  out << "P6\n240 240\n255\n";
  for (int i = 0; i < 240 * 240; ++i) {
    const auto p = surface.Pixels()[i];
    const char pixel[] = {static_cast<char>(((p >> 11) & 31) * 255 / 31),
                          static_cast<char>(((p >> 5) & 63) * 255 / 63),
                          static_cast<char>((p & 31) * 255 / 31)};
    out.write(pixel, 3);
  }
}
}

int main(int argc, char** argv) {
  namespace fs = std::filesystem;
  using gb::ui::Screen;
  using gb::platform::Button;
  const fs::path dir = fs::temp_directory_path() / ("gamebird-flow-" + std::to_string(getpid()));
  fs::create_directories(dir);
  const fs::path previews = argc > 1 ? argv[1] : "";
  Args args;
  args.db_path = (dir / "catalog.db").string();
  args.settings_path = (dir / "settings.json").string();
  args.systems_dir = (dir / "systems.d").string();
  const auto core = dir / "snes9x_libretro.so";
  std::ofstream(core) << "core";
  gb::db::Database db;
  Expect(db.Open(args.db_path) && db.InitSchema(), "catalog initialized");
  const std::string command = "/bin/true -L " + core.string() + " {rom_path}";
  Expect(db.UpsertSystem({"snes", "Super Nintendo", ".sfc", "retroarch", command}), "system inserted");
  Expect(db.UpsertSystem({"gb", "Game Boy", ".gb", "retroarch", command}), "second system inserted");
  for (const auto& title : {"Chrono Trigger", "Super Metroid", "Zelda"}) {
    const auto rom = dir / (std::string(title) + ".sfc");
    std::ofstream(rom) << "rom";
    Expect(db.UpsertGame({.system_id="snes", .library_root=dir.string(), .path=rom.string(),
        .filename=rom.filename().string(), .title=title, .sort_title=title, .size_bytes=3}), "game inserted");
  }
  LibraryState lib;
  {
    // Exercise the shortcut and a fresh UI each boot with a simulated mixer.
    const auto mixer = dir / "amixer";
    const auto state = dir / "volume";
    const auto level = dir / "level";
    std::ofstream(mixer) << R"sh(#!/bin/sh
cd "${0%/*}" || exit 1
case "$*" in
  "-M -c 0 sset PCM 5%+") value=37 ;;
  "-M -c 0 sset PCM 5%-") value=0 ;;
  "-M -c 0 sset PCM "[0-9]*%) value=${6%\%} ;;
  *) exit 1 ;;
esac
echo "Mono: Playback 123 [$value%] [on]"
test ! -f fail || exit 1
echo "$value" > level
)sh";
    fs::permissions(mixer, fs::perms::owner_all);
    fs::create_symlink("/usr/bin/timeout", dir / "timeout");
    const std::string old_path = std::getenv("PATH");
    setenv("PATH", dir.c_str(), 1);
    auto boot = [&](std::vector<Button> buttons, bool tv = false, bool delayed_output = false) {
      LibraryState fresh;
      fresh.tv_mode = tv;
      auto boot_args = args;
      if (delayed_output) boot_args.presenter = "fbdev";
      fresh.settings.menu_sounds = false;
      int polls = 0;
      RunUiLoop([&](gb::platform::InputFrame& input, int) {
          if (++polls > 1 || buttons.empty()) {
            if (delayed_output && polls <= 100) {
              gb::core::SleepMs(20);
              int value = -1;
              std::ifstream(level) >> value;
              if (!fs::exists(dir / "ready") || value != 37) return false;
            }
            input.quit_requested = true;
            return false;
          }
          for (const auto button : buttons) {
            gb::platform::InputEvent event;
            event.button = button;
            event.raw_type = 1;
            event.raw_value = 1;
            input.events.push_back(event);
          }
          return true;
        }, [](const gb::render::Surface240&) {}, [](int, std::string&) { return 0; },
        [](std::string&) { return 0; }, nullptr, db, fresh, boot_args);
      return fresh.volume_percent;
    };
    auto read = [](const fs::path& file) {
      int value = -1;
      std::ifstream(file) >> value;
      return value;
    };
    boot({});
    Expect(!fs::exists(level), "no mixer write on first boot");
    Expect(boot({Button::Start, Button::Up}) == 37 && read(state) == 37 &&
           !fs::exists(args.settings_path), "save actual PCM level without saving menu settings");
    fs::remove(level);
    boot({}, true);
    Expect(!fs::exists(level), "TV mode skips handheld volume restore");
    boot({});
    Expect(read(level) == 37, "new shell restores the last successful volume");
    std::ofstream(dir / "fail").put('1');
    Expect(boot({Button::Start, Button::Down}) == -1 && read(state) == 37,
           "failed mixer commands preserve saved volume");
    fs::remove(dir / "fail");
    boot({Button::Start, Button::Down});
    fs::remove(level);
    boot({});
    Expect(read(level) == 0, "zero volume survives reboot");
    fs::remove(level);
    std::ofstream(state) << "101\n";
    boot({});
    Expect(!fs::exists(level), "invalid saved volume leaves mixer untouched");
    fs::remove(state);
    // WirePlumber can expose a dummy output first, then set PCM to its own
    // default. A shortcut used while it starts must survive that reset.
    const auto pactl = dir / "pactl";
    std::ofstream(pactl) << R"sh(#!/bin/sh
cd "${0%/*}" || exit 1
if test ! -f dummy; then
  echo dummy > dummy
  echo '1 auto_null'
else
  echo 40 > level
  echo ready > ready
  echo '2 alsa_output.platform-test'
fi
)sh";
    fs::permissions(pactl, fs::perms::owner_all);
    fs::create_directories(dir / "pulse");
    std::ofstream(dir / "pulse/native").put('1');
    const char* runtime = std::getenv("XDG_RUNTIME_DIR");
    const std::string old_runtime = runtime ? runtime : "";
    setenv("XDG_RUNTIME_DIR", dir.c_str(), 1);
    std::ofstream(state) << "35\n";
    boot({Button::Start, Button::Up}, false, true);
    Expect(fs::exists(dir / "ready") && read(level) == 37 && read(state) == 37,
           "restore latest shortcut after hardware output replaces dummy sink");
    if (runtime) setenv("XDG_RUNTIME_DIR", old_runtime.c_str(), 1);
    else unsetenv("XDG_RUNTIME_DIR");
    fs::remove(state);
    setenv("PATH", old_path.c_str(), 1);
  }
  {
    const auto root = dir / "proc";
    auto comm = [&](const char* pid, const char* name) {
      fs::create_directories(root / pid);
      std::ofstream(root / pid / "comm") << name << '\n';
    };
    comm("self", "retroarch");
    comm("1", "retroarch-test");
    comm("0", "retroarch");
    comm("2foo", "retroarch");
    comm("3", "gblaunch-test");
    Expect(!gb::hud::FindGame(root, 0).pid, "ignore nonnumeric PIDs and partial process names");
    comm("10", "gblaunch");
    comm("11", "quake2");
    const auto native = gb::hud::FindGame(root, 0);
    Expect(native.pid == 10 && !native.retroarch, "detect a native game through gblaunch");
    Expect(gb::hud::ScanGames(root).emulators.empty(), "exclude native games from RetroArch exit targets");
    comm("42", "retroarch");
    const auto emulator = gb::hud::FindGame(root, native.pid);
    Expect(emulator.pid == 42 && emulator.retroarch, "prefer RetroArch over its waiting launcher");
    comm("43", "retroarch");
    Expect(gb::hud::FindGame(root, 42).pid == 42, "keep the active RetroArch PID");
    Expect(gb::hud::ScanGames(root).emulators.size() == 2, "find both RetroArch processes");
    comm("42", "other");
    Expect(gb::hud::FindGame(root, 42).pid == 43, "discard a reused PID");
    fs::remove(root / "43/comm");
    Expect(gb::hud::FindGame(root, 43).pid == 10, "fall back to the remaining launcher");
    fs::remove(root / "10/comm");
    Expect(!gb::hud::FindGame(root, 10).pid, "clear the game after launcher exit");
  }
  {
    const auto wifi = ParseWifiConnection(
        "GENERAL.STATE:100 (connected)\nGENERAL.CONNECTION:Home\\:WiFi\n"
        "GENERAL.IP4-CONNECTIVITY:2 (portal)\nIP4.ADDRESS[1]:192.168.100.200/24\n");
    Expect(wifi.connected && wifi.portal && wifi.ssid == "Home:WiFi" &&
               wifi.ipv4 == "192.168.100.200", "Wi-Fi reports its full IPv4 and portal state");
    const auto down = ParseWifiConnection(
        "GENERAL.STATE:30 (disconnected)\nIP4.ADDRESS[1]:192.168.100.200/24\n");
    Expect(!down.connected && down.ipv4.empty(), "Wi-Fi drops a stale IP on disconnect");
    Expect(ParseWifiSecurity("--") == WifiSecurity::Open &&
               ParseWifiSecurity("WPA2") == WifiSecurity::Password &&
               ParseWifiSecurity("WPA2 802.1X") == WifiSecurity::Enterprise &&
               ParseWifiSecurity("OWE") == WifiSecurity::EnhancedOpen,
           "Wi-Fi asks for a password only for personal security");
    for (const auto page : gb::ui::screens::kWifiKeyboardPages) {
      Expect(page.size() == 36, "Wi-Fi keyboard page fills every cell");
    }
    const auto stdin_capture = gb::platform::RunProcessCapture({"/bin/cat"}, "aB<'\\$>\n");
    Expect(stdin_capture.process.exit_code == 0 && stdin_capture.output == "aB<'\\$>\n",
           "connecting tools can receive literal password text through stdin");
  }
  auto update_status = [](const std::string& fields) {
    std::istringstream input(fields);
    return ParseUpdateStatus(input, "this-boot", 200);
  };
  const auto completed_update = update_status(
      "phase=REBOOTING\nprogress=100\nreboot_required=1\n"
      "boot_id=previous-boot\nchecked_at=300\n");
  Expect(!UpdateIsBusy(completed_update) && !completed_update.reboot_required &&
      completed_update.phase == "READY", "previous boot completion unlocks update check despite clock changes");
  const auto legacy_update = update_status(
      "phase=REBOOTING\nprogress=100\nreboot_required=1\nchecked_at=100\n");
  Expect(!UpdateIsBusy(legacy_update) && legacy_update.progress == 0,
      "old updater completion recovers using boot timestamp");
  const auto interrupted_update = update_status(
      "phase=BUILDING GAMEBIRD\nshell_update=1\nboot_id=previous-boot\n");
  Expect(!UpdateIsBusy(interrupted_update) && !interrupted_update.shell_update,
      "interrupted previous boot can check again");
  const auto active_update = update_status(
      "phase=BUILDING GAMEBIRD\nprogress=72\nboot_id=this-boot\nchecked_at=100\n");
  Expect(UpdateIsBusy(active_update) && active_update.progress == 72,
      "current boot install stays protected even after clock adjustment");
  Expect(UpdateIsBusy(update_status("phase=REBOOTING\nchecked_at=300\n")),
      "current legacy reboot stays protected");
  const auto available_update = update_status(
      "phase=UPDATE AVAILABLE\nshell_update=1\nboot_id=previous-boot\n");
  Expect(available_update.shell_update && !UpdateIsBusy(available_update),
      "completed availability check remains usable across boots");
  const auto os_offer = update_status(
      "phase=UPDATE AVAILABLE\nos_updates=260\nshell_update=0\nreboot_required=1\n");
  Expect(!UpdateNeedsRestart(os_offer), "pending OS updates offer Install, even when they will require a reboot");
  Expect(UpdateNeedsRestart(update_status("phase=RESTART REQUIRED\nreboot_required=1\n")),
      "only a completed installation awaiting reboot offers Restart");
  const auto versioned_update = update_status(
      "phase=VERIFYING GAMEBIRD\ninstalled_commit=abc123\nremote_commit=def456\noperation_id=new-run\n");
  Expect(UpdateIsBusy(versioned_update) && versioned_update.installed_commit == "abc123" &&
      versioned_update.remote_commit == "def456", "version identities and verification phase are parsed");
  {
    LibraryState update_lib;
    update_lib.update_status = available_update;
    update_lib.update_status.operation_id = "old-run";
    StartUpdateAction(update_lib, true);
    Expect(UpdateIsBusy(update_lib.update_status) && update_lib.update_action_pending &&
        !update_lib.update_start_result.valid(), "install queues visible feedback without starting a service");
    Expect(!ApplyUpdateStatus(update_lib, available_update) &&
        update_lib.update_status.phase == "STARTING", "old status cannot replace queued feedback");
    std::promise<gb::platform::ProcessResult> service;
    update_lib.update_action_pending = false;
    update_lib.update_waiting_for_status = true;
    update_lib.update_start_ms = gb::core::NowMs();
    update_lib.update_start_result = service.get_future();
    Expect(!PollUpdateAction(update_lib), "slow service start is polled without blocking UI");
    Expect(!ApplyUpdateStatus(update_lib, versioned_update), "status waits for service-start result");
    service.set_value({.launched=true, .exited_normally=true, .exit_code=0, .error={}});
    PollUpdateAction(update_lib);
    auto stale = available_update;
    stale.operation_id = "old-run";
    Expect(!ApplyUpdateStatus(update_lib, stale), "completed service start still rejects stale availability");
    Expect(ApplyUpdateStatus(update_lib, versioned_update) &&
        !update_lib.update_waiting_for_status, "new updater operation takes over progress");

    StartUpdateAction(update_lib, false);
    update_lib.update_action_pending = false;
    update_lib.update_waiting_for_status = true;
    std::promise<gb::platform::ProcessResult> failed_service;
    update_lib.update_start_result = failed_service.get_future();
    failed_service.set_value({.launched=true, .exited_normally=true, .exit_code=1, .error={}});
    Expect(PollUpdateAction(update_lib) && update_lib.update_status.phase == "ERROR",
        "service authorization failure becomes a visible error");
    Expect(!ApplyUpdateStatus(update_lib, versioned_update) && update_lib.update_status.phase == "ERROR",
        "stale progress cannot erase service-start failure");
  }
  lib.db_ready = true;
  lib.settings.show_diagnostics = false;
  LoadSystems(db, lib);
  lib.system_artwork_dir = (dir / "system-art").string();
  auto cards = BuildSystemCards(lib);
  Expect(cards.size() == lib.systems.size(), "bundled art does not add systems");
  for (std::size_t i = 0; i < lib.systems.size(); ++i) {
    if (lib.systems[i].id != "snes") continue;
    Expect(fs::is_regular_file(cards[i].icon_path) && fs::is_regular_file(cards[i].logo_path),
           "supported system gets bundled console and logo without data artwork");
    fs::create_directories(lib.system_artwork_dir);
    const auto custom = fs::path(lib.system_artwork_dir) / "snes-logo.png";
    fs::copy_file(cards[i].logo_path, custom);
    cards = BuildSystemCards(lib);
    Expect(cards[i].logo_path == custom.string() && fs::is_regular_file(cards[i].icon_path),
           "custom logo takes priority while console keeps its bundled default");
  }
  const auto snes = std::find_if(lib.systems.begin(), lib.systems.end(), [](const auto& system) { return system.id == "snes"; });
  SelectSystem(db, lib, static_cast<int>(snes - lib.systems.begin()));
  gb::ui::UIState ui;
  ui.show_diagnostics = false;
  {
    LibraryState update_lib;
    gb::ui::UIState update_ui;
    update_ui.show_diagnostics = false;
    update_ui.screen = Screen::Update;
    update_lib.update_status = versioned_update;
    update_lib.update_status.installed_commit = "c8cf121789";
    update_lib.update_status.remote_commit = "a123456789";
    update_lib.update_status.message = "Verifying protected installation";
    update_lib.update_status.progress = 96;
    SavePreview(previews, "10-update-verifying", update_ui, update_lib);
    update_lib.update_status = available_update;
    HandleButton(Button::A, update_ui, update_lib, db, args);
    Expect(update_lib.update_action_pending && update_ui.needs_redraw &&
        UpdateIsBusy(update_lib.update_status), "A changes update screen before executing work");
    SavePreview(previews, "11-update-starting", update_ui, update_lib);
    HandleButton(Button::B, update_ui, update_lib, db, args);
    Expect(update_ui.screen == Screen::Update, "repeated input cannot hide busy update screen");
    update_lib.update_status.phase = "ERROR";
    update_lib.update_status.message = "Shell update did not survive restart; check update log";
    SavePreview(previews, "12-update-failed", update_ui, update_lib);
  }
  {
    LibraryState tool_lib;
    tool_lib.settings.menu_sounds = false;
    gb::ui::UIState tool_ui;
    tool_ui.screen = Screen::Tools;
    tool_lib.tools_selected = 4;
    HandleButton(Button::A, tool_ui, tool_lib, db, args);
    Expect(tool_lib.pending_tool_action == 4 && tool_lib.status == "Exporting diagnostics...",
        "slow tools queue feedback before touching disk");
    Args tool_args = args;
    tool_args.diagnostics_dir = (dir / "diagnostics").string();
    int polls = 0, presentations = 0;
    RunUiLoop([&](gb::platform::InputFrame& input, int) {
        if (++polls > 1) input.quit_requested = true;
        return false;
      }, [&](const gb::render::Surface240&) {
        ++presentations;
        Expect(!fs::exists(tool_args.diagnostics_dir), "busy frame is presented before diagnostic export");
      }, [](int, std::string&) { return 0; }, [](std::string&) { return 0; },
      nullptr, db, tool_lib, tool_args);
    Expect(presentations > 0 && fs::exists(tool_args.diagnostics_dir),
        "queued tool runs after feedback is presented");
  }
  {
    LibraryState menus;
    menus.settings.show_diagnostics = false;
    menus.settings.menu_sounds = false;
    int poll = 0;
    RunUiLoop([&](gb::platform::InputFrame& input, int wait_ms) {
        switch (++poll) {
          case 1: return false;  // Initial home frame.
          case 2: input.pressed = {Button::Up}; break;
          case 3:
            Expect(wait_ms <= 25, "motion polls input before the next animation frame");
            input.pressed = {Button::A, Button::Up, Button::Up, Button::A};
            break;
          default:
            Expect(wait_ms == 250, "disabling animations immediately restores idle polling");
            input.quit_requested = true;
        }
        return true;
      }, [](const gb::render::Surface240&) {},
      [](int, std::string&) { return 0; }, [](std::string&) { return 0; },
      nullptr, db, menus, args);
    Expect(menus.settings_selected == 6 && !menus.settings.menu_animations &&
           !menus.settings.menu_sounds, "rapid navigation reaches the correct independent toggle");
  }
  {
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    LibraryState launch;
    launch.pending_launch_retroarch_menu = true;
    bool started = false, black = false;
    int polls = 0;
    RunUiLoop([&](gb::platform::InputFrame& input, int) {
        if (++polls > 2) input.quit_requested = true;
        return false;
      }, [&](const gb::render::Surface240& frame) {
        black = std::all_of(frame.Pixels(), frame.Pixels() + 240 * 240,
                            [](auto pixel) { return pixel == 0; });
      }, [](int, std::string&) { return 0; },
      [&](std::string&) {
        started = true;
        Expect(black && !SDL_WasInit(SDL_INIT_AUDIO), "launcher yields display and audio before RetroArch");
        return 0;
      }, nullptr, db, launch, args);
    Expect(started && !black && !SDL_WasInit(SDL_INIT_AUDIO), "shell paints on return and releases audio at exit");
  }
  RefreshContinue(db, lib, ui);
  Expect(ui.screen == Screen::Home && !ui.continue_available, "first boot shows useful empty Home");
  ui.home_selected = gb::ui::HomeIndex(gb::ui::HomeItem::Browse);
  SavePreview(previews, "01-first-boot", ui, lib);
  auto press = [&](Button button) { HandleButton(button, ui, lib, db, args); RememberBrowse(lib, ui); };
  ui.home_selected = gb::ui::HomeIndex(gb::ui::HomeItem::Browse); press(Button::A);
  Expect(ui.screen == Screen::Systems, "A opens browse");
  press(Button::Start);
  Expect(ui.screen == Screen::SystemMenu, "Start opens system menu");
  SavePreview(previews, "02-system-menu", ui, lib);
  press(Button::B); press(Button::A); press(Button::Down);
  Expect(ui.screen == Screen::GameList && lib.games[lib.game_selected].title == "Super Metroid", "browse selected game");
  const int metroid = lib.games[lib.game_selected].id;
  SavePreview(previews, "03-game-browser", ui, lib);
  press(Button::A);
  Expect(ui.screen == Screen::GameMenu && lib.pending_launch_game_id == 0, "A opens game menu without launching");
  Expect(GameActions(lib).front().first == GameAction::Fresh, "no nonexistent Resume action");
  SavePreview(previews, "04-new-game-menu", ui, lib);
  auto choose = [&](GameAction action) {
    const auto actions = GameActions(lib);
    for (std::size_t i = 0; i < actions.size(); ++i)
      if (actions[i].first == action) { lib.context_selected = static_cast<int>(i); press(Button::A); return; }
    Expect(false, "requested action exists");
  };
  choose(GameAction::Favorite);
  Expect(lib.menu_game.is_favorite, "favorite action is in menu");
  choose(GameAction::Details);
  Expect(ui.screen == Screen::Details, "details opened");
  SavePreview(previews, "05-details", ui, lib);
  press(Button::B);
  Expect(ui.screen == Screen::GameMenu, "B returns from details to menu");
  choose(GameAction::Options);
  Expect(ui.screen == Screen::LaunchOptions && lib.launch_options_game_id == metroid, "options use contextual game's identity");
  press(Button::B); press(Button::B);
  Expect(ui.screen == Screen::GameList && lib.games[lib.game_selected].id == metroid, "back restores exact game");
  press(Button::B); press(Button::A);
  Expect(lib.games[lib.game_selected].id == metroid, "reopening console preserves game");
  press(Button::Right); press(Button::Left);
  Expect(lib.games[lib.game_selected].id == metroid, "switching consoles preserves per-system game");
  // Insert a title before the selected item to exercise ID-based restoration.
  const auto added = dir / "A new game.sfc"; std::ofstream(added) << "rom";
  db.UpsertGame({.system_id="snes", .library_root=dir.string(), .path=added.string(),
      .filename=added.filename().string(), .title="A new game", .sort_title="A new game", .size_bytes=3});
  ReloadGameList(db, lib);
  Expect(lib.games[lib.game_selected].id == metroid, "catalog rescan does not jump selection");
  gb::core::EffectiveLaunch effective; std::string error;
  Expect(gb::core::ResolveEffectiveLaunch(db, metroid, effective, error), "resolve game");
  const auto save_dir = gb::core::ContinueDirectory(args.db_path, effective);
  fs::create_directories(save_dir);
  std::ofstream(save_dir / "current.auto") << "save";
  std::ofstream(save_dir / "previous.auto") << "previous";
  db.UpdateLastPlayed(metroid, 123456789);
  ui.screen = Screen::Home; ui.home_selected = gb::ui::HomeIndex(gb::ui::HomeItem::Continue);
  RefreshContinue(db, lib, ui);
  Expect(ui.continue_available && ui.continue_title == "Super Metroid", "last game featured");
  SavePreview(previews, "06-continue-home", ui, lib);
  press(Button::A);
  Expect(lib.can_resume && lib.can_resume_backup, "current and previous saves offered");
  SavePreview(previews, "07-resume-menu", ui, lib);
  press(Button::A);
  Expect(lib.pending_launch_game_id == metroid && lib.pending_play_mode == gb::core::PlayMode::Resume, "Continue takes two A presses to resume");
  lib.pending_launch_game_id = 0;
  choose(GameAction::Fresh);
  Expect(lib.pending_play_mode == gb::core::PlayMode::Fresh && fs::exists(save_dir / "current.auto"), "start fresh leaves save untouched before successful exit");
  lib.pending_launch_game_id = 0;
  choose(GameAction::Backup);
  Expect(lib.pending_play_mode == gb::core::PlayMode::Backup, "previous save intent passed to launcher");
  lib.pending_launch_game_id = 0;
  choose(GameAction::Hide);
  Expect(ui.screen == Screen::Home && !ui.continue_available, "hidden game removed from Continue");
  std::string save_error;
  Expect(gb::core::SaveBrowseState(args.db_path, lib.browse, save_error), "persist positions");
  gb::core::BrowseState restored;
  Expect(gb::core::LoadBrowseState(args.db_path, restored) && restored == lib.browse, "positions survive restart");

  // Opening the first Start-menu entry imports native launchers and refreshes
  // the real catalog, while B returns to the shell without a launch or reboot.
  const auto apps = dir / "apps";
  const auto nest = dir / "nest";
  fs::create_directories(apps);
  fs::create_directories(nest / "games");
  fs::create_directories(args.systems_dir);
  args.defaults_json = (dir / "defaults.json").string();
  args.nest_config = (dir / "nest-config.json").string();
  std::ofstream(args.defaults_json) << "{\"library\":{\"roots\":[\"" << apps.string() << "\"]}}";
  std::ofstream(args.nest_config) << "{\"api_base_url\":\"file://" << dir.string()
      << "\",\"cdn_base_url\":\"file://" << dir.string()
      << "\",\"legacy_data_dir\":\"" << (dir / "legacy-store").string() << "\"}";
  std::ofstream(fs::path(args.systems_dir) / "apps.json") << R"({"id":"apps","name":"GAMEBIRD","rom_extensions":[".gbgame"],"launch_type":"exec","launch_template":"{rom_path}"})";
  fs::create_directories(nest / "games/test-game");
  std::ofstream(nest / "games/test-game/game.json") << R"({"format_version":1,"runtime":"python3","entrypoint":"main.py"})";
  std::ofstream(nest / "games/test-game/main.py") << "print('fixture')\n";
  std::ofstream(nest / "installed_games.json") << "{\"games\":[{\"id\":\"test-game\",\"title\":\"Test Game!\","
      << "\"installed_version\":\"1.0.0\",\"package_format_version\":1,\"install_path\":\"" << (nest / "games/test-game").string()
      << "\",\"installed_files\":[\"game.json\",\"main.py\"]}]}";
  fs::create_directories(nest / "cache");
  std::ofstream(nest / "cache/catalog.json") << R"({"games":[{"id":"test-game","slug":"test-game","title":"Test Game!","icon_url":"store-cover.png"}]})";
  fs::copy_file(gb::render::BundledSystemArt("apps-icon.png"),dir / "store-cover.png");
  {
    gb::nest::Service preload(NestConfig(args));
    preload.CacheImage("store-cover.png");
  }
  ui.screen = Screen::Home;
  ui.home_selected = gb::ui::HomeIndex(gb::ui::HomeItem::Nest);
  SavePreview(previews, "08-nest-start-menu", ui, lib);
  press(Button::A);
  Expect(ui.screen == Screen::Nest && lib.nest, "top Start entry opens integrated Nest");
  for (int i = 0; lib.nest && lib.nest->Busy() && i < 2000; ++i) {
    lib.nest->Tick();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  Expect(lib.nest && !lib.nest->Busy(), "Nest initializes without network access");
  if (lib.nest && lib.nest->TakeLibraryChanged()) RefreshNestLibrary(db, lib, args);
  std::vector<gb::db::GameSummary> nest_games;
  db.ListGamesBySystem("apps", false, nest_games);
  Expect(nest_games.size() == 1 && nest_games.front().title == "Test Game!", "Nest launcher enters shell catalog with publisher title");
  gb::db::GameDetails nest_details;
  Expect(!nest_games.empty() && db.GetGameDetails(nest_games.front().id,nest_details) &&
      nest_details.box_art_path == (apps / "nest-test-game.png").string(),
      "opening Nest repairs legacy store-only artwork and registers it in the GAMEBIRD library");
  gb::render::ImageCache art;
  std::string artwork_error;
  Expect(art.LoadImage(nest_details.box_art_path,artwork_error) != nullptr,
      "registered Nest store cover is usable by the library renderer");
  lib.current_system_id = "apps";
  lib.game_list_view = GameListView::System;
  lib.details.box_art_path.clear();
  RefreshNestLibrary(db,lib,args);
  Expect(lib.details.box_art_path == nest_details.box_art_path,
      "Nest library refresh replaces the selected game's stale NO ART details");
  SavePreview(previews, "09-integrated-nest", ui, lib);
  press(Button::Down); press(Button::A);  // Installed games.
  for (int i = 0; lib.nest && lib.nest->Busy() && i < 2000; ++i) {
    PollNest(db, lib, ui, args);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  press(Button::X); PollNest(db, lib, ui, args);
  Expect(!nest_games.empty() && lib.pending_launch_game_id == nest_games.front().id &&
      lib.pending_play_mode == gb::core::PlayMode::Fresh, "Nest Play enters normal shell launch pipeline");
  lib.pending_launch_game_id = 0;
  press(Button::B);  // Installed games -> Nest home.
  press(Button::B);
  Expect(ui.screen == Screen::Home && ui.running && lib.pending_launch_game_id == 0, "B returns from Nest to shell without launching or exiting");
  lib.nest.reset();
  db.Close(); fs::remove_all(dir);
  return failures ? 1 : 0;
}
