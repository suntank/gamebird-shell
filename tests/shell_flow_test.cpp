// Exercise the real shell router with an isolated catalog, without SDL or GPIO.
#define main gamebird_shell_program_main
#include "../src/main.cpp"
#undef main
#include <iostream>
#include <thread>
#include <SDL2/SDL.h>
#include "render/image_cache.h"
#include "nest_zip_fixture.h"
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
    Expect(read(level) == 90, "first boot applies 90 percent on the handheld");
    std::ofstream(state) << "40\n";
    boot({});
    Expect(read(level) == 40 && read(state) == 40, "saved 40 percent survives another boot");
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
    Expect(read(level) == 90, "invalid saved volume restores the factory default");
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
    const std::string pad = "GameBird Controls";
    const auto* previous_n64_flag = std::getenv("GAMEBIRD_N64_DIGITAL");
    const std::optional<std::string> previous_n64 = previous_n64_flag
        ? std::optional<std::string>(previous_n64_flag) : std::nullopt;
    unsetenv("GAMEBIRD_N64_DIGITAL");
    const auto defaults = gb::core::BuildRetroArchInputConfig(
        pad, RetroArchBindings(nullptr, pad, "n64"));
    Expect(defaults.find("input_player1_l_y_minus_btn = \"8\"") != std::string::npos &&
           defaults.find("input_player1_l_y_plus_btn = \"9\"") != std::string::npos &&
           defaults.find("input_player1_l_x_minus_btn = \"10\"") != std::string::npos &&
           defaults.find("input_player1_l_x_plus_btn = \"11\"") != std::string::npos,
           "N64 uses GamePi13 D-pad buttons for the stick without a saved profile");
    auto stick_only = [](const std::string& cfg) {
      for (const std::string dir : {"up", "down", "left", "right"}) {
        if (cfg.find("input_player1_" + dir + "_btn = \"12\"") == std::string::npos) return false;
      }
      return true;
    };
    Expect(stick_only(defaults), "N64 suppresses autoconfig D-pad duplicates without a profile");
    InputProfile profile;
    profile.retroarch_bindings[ButtonIndex(Button::Up)] = "btn:9";
    profile.retroarch_bindings[ButtonIndex(Button::Right)] = "btn:11";
    profile.retroarch_bindings[ButtonIndex(Button::LeftStickRight)] = "btn:2";
    const auto custom = gb::core::BuildRetroArchInputConfig(
        pad, RetroArchBindings(&profile, pad, "n64"));
    Expect(custom.find("input_player1_up_btn = \"12\"") != std::string::npos &&
           custom.find("input_player1_l_y_minus_btn = \"9\"") != std::string::npos &&
           custom.find("input_player1_right_btn = \"11\"") != std::string::npos &&
           custom.find("input_player1_l_x_plus_btn = \"2\"") != std::string::npos &&
           custom.find("input_player1_l_x_plus_btn = \"11\"") == std::string::npos,
           "N64 uses remapped directions and keeps distinct digital and stick bindings");
    InputProfile inverted;
    inverted.retroarch_bindings[ButtonIndex(Button::LeftStickUp)] = "btn:9";
    inverted.retroarch_bindings[ButtonIndex(Button::LeftStickDown)] = "btn:8";
    const auto flipped = gb::core::BuildRetroArchInputConfig(
        pad, RetroArchBindings(&inverted, pad, "n64"));
    Expect(stick_only(flipped) &&
           flipped.find("input_player1_l_y_minus_btn = \"9\"") != std::string::npos &&
           flipped.find("input_player1_l_y_plus_btn = \"8\"") != std::string::npos,
           "an inverted N64 stick suppresses both duplicated D-pad directions");
    Expect(RetroArchBindings(&profile, pad, "snes").size() == 3 &&
           RetroArchBindings(&profile, pad, "").size() == 3 &&
           RetroArchBindings(nullptr, "External Pad", "n64").empty(),
           "stick fallback stays out of other systems, saved profiles and external pads");
    Expect(defaults.find("input_player1_l2_btn = \"5\"") != std::string::npos &&
           defaults.find("input_player1_r_btn = \"12\"") != std::string::npos,
           "N64 R drives Z without retriggering AutoConfig R");
    profile.retroarch_bindings[ButtonIndex(Button::R)] = "btn:4";
    auto swapped = RetroArchBindings(&profile, pad, "n64");
    Expect(std::find(swapped.begin(), swapped.end(), std::make_pair(std::string("l2"), std::string("btn:4"))) != swapped.end(),
           "N64 follows a remapped R");
    profile.retroarch_bindings[ButtonIndex(Button::L2)] = "btn:2";
    const auto explicit_z = gb::core::BuildRetroArchInputConfig(
        pad, RetroArchBindings(&profile, pad, "n64"));
    Expect(explicit_z.find("input_player1_l2_btn = \"2\"") != std::string::npos &&
           explicit_z.find("input_player1_r_btn = \"4\"") != std::string::npos,
           "explicit N64 Z and R remain distinct");

    LibraryState handheld;
    handheld.input_profiles = ParseInputProfiles(
        "GameBird Controls|RUp=btn:8,RDown=btn:9,RLeft=btn:10,RRight=btn:11,RL=btn:4,RR=btn:5,"
        "RStart=btn:7,RSelect=btn:6;External Pad|RL-Up=axis:-1,RL-Right=axis:+0,RR=btn:9");
    gb::platform::EvdevDeviceInfo gpio;
    gpio.name = pad;
    gpio.is_gamepad = true;
    handheld.input_devices.push_back(gpio);
    auto config = [](const ActiveRetroArchInput& active) {
      return gb::core::BuildRetroArchInputConfig(active.device_name, active.bindings, active.indices);
    };
    auto select_game = [&](const char* system) {
      handheld.menu_game.system_id = system;
      return SelectRetroArchInput(handheld, RetroArchInputUse::Game);
    };
    const auto late = config(select_game("n64"));
    Expect(stick_only(late) &&
           late.find("input_player1_joypad_index = \"0\"") != std::string::npos &&
           late.find("input_player1_l_y_minus_btn = \"8\"") != std::string::npos &&
           late.find("input_player1_l_x_plus_btn = \"11\"") != std::string::npos &&
           late.find("input_player1_l2_btn = \"5\"") != std::string::npos,
           "lone GPIO pad gets handheld bindings before js0 is discovered");
    handheld.input_devices[0].joypad_index = 0;
    Expect(config(select_game("n64")) == late, "late and normal joystick association agree");
    const auto* previous_flag = std::getenv("GAMEBIRD_PSX_DIGITAL");
    const std::optional<std::string> previous = previous_flag
        ? std::optional<std::string>(previous_flag) : std::nullopt;
    unsetenv("GAMEBIRD_PSX_DIGITAL");
    const auto dual = select_game("psx");
    Expect(dual.psx_pad == PsxPad::DualShock &&
           config(dual).find("input_player1_l_y_plus_btn = \"9\"") != std::string::npos &&
           config(dual).find("input_player1_down_btn = \"9\"") != std::string::npos &&
           config(dual).find("input_player1_r_btn = \"5\"") != std::string::npos &&
           config(dual).find("input_player1_l2_btn") == std::string::npos,
           "PS1 DualShock mirrors digital directions while preserving both shoulder buttons");
    setenv("GAMEBIRD_N64_DIGITAL", "1", 1);
    const auto dpad = config(select_game("n64"));
    Expect(dpad.find("input_player1_down_btn = \"9\"") != std::string::npos &&
           dpad.find("input_player1_right_btn = \"11\"") != std::string::npos &&
           dpad.find("input_player1_l_x_") == std::string::npos &&
           dpad.find("input_player1_l_y_") == std::string::npos &&
           dpad.find("input_player1_l2_btn = \"5\"") != std::string::npos &&
           dpad.find("input_player1_r_btn = \"12\"") != std::string::npos,
           "N64 digital fallback keeps Z but omits synthetic stick actions");
    Expect(config(select_game("psx")) == config(dual), "N64 digital fallback leaves PS1 alone");
    setenv("GAMEBIRD_N64_DIGITAL", "0", 1);
    Expect(config(select_game("n64")) == late, "N64 digital fallback requires explicit opt-in");
    setenv("GAMEBIRD_PSX_DIGITAL", "1", 1);
    const auto digital = select_game("psx");
    Expect(digital.psx_pad == PsxPad::Digital && config(digital).find("l_y_plus") == std::string::npos &&
           config(digital).find("input_player1_down_btn = \"9\"") != std::string::npos,
           "PS1 digital fallback omits synthesized stick inputs");
    Expect(config(select_game("n64")) == late, "PS1 fallback cannot disable the N64 stick");
    if (previous) setenv("GAMEBIRD_PSX_DIGITAL", previous->c_str(), 1);
    else unsetenv("GAMEBIRD_PSX_DIGITAL");
    for (auto use : {RetroArchInputUse::SaveProfile, RetroArchInputUse::Menu}) {
      const auto generic = SelectRetroArchInput(handheld, use);
      Expect(generic.psx_pad == PsxPad::Default && config(generic) == config(digital),
             "per-game controls stay out of saved input profiles and the RetroArch menu");
    }
    for (auto id : {"nes", "snes", "genesis", "gb", "gbc", "gba", "apps"}) {
      const auto generic = select_game(id);
      Expect(generic.psx_pad == PsxPad::Default && config(generic) == config(digital),
             "unrelated systems retain the original digital inputs");
    }
    gb::platform::EvdevDeviceInfo external;
    external.name = "External Pad";
    external.is_gamepad = true;
    external.joypad_index = 0;
    handheld.input_devices[0].joypad_index = -1;
    handheld.input_devices.push_back(external);
    const auto active_pad = select_game("n64");
    Expect(active_pad.device_name == external.name &&
           config(active_pad).find("input_player1_l_y_minus_axis = \"-1\"") != std::string::npos &&
           config(active_pad).find("input_player1_l_x_plus_axis = \"+0\"") != std::string::npos &&
           config(active_pad).find("input_player1_l2_btn") == std::string::npos &&
           select_game("psx").psx_pad == PsxPad::Default,
           "late GPIO device never replaces a known external analog controller");
    handheld.input_devices[0].joypad_index = 2;
    const auto attached = select_game("n64");
    Expect(attached.device_name == pad && attached.indices == std::vector<int>{2, 0},
           "a known built-in joystick remains first even when an external pad owns js0");
    handheld.tv_mode = true;
    Expect(config(select_game("n64")) == config(active_pad) &&
           select_game("psx").psx_pad == PsxPad::Default, "TV mode keeps external bindings");
    if (previous_n64) setenv("GAMEBIRD_N64_DIGITAL", previous_n64->c_str(), 1);
    else unsetenv("GAMEBIRD_N64_DIGITAL");
  }
  {
    // Reproduce the reported 081f:e401 pad, including its trailing spaces,
    // late joydev slot and a layout where two kernel buttons once aliased.
    LibraryState tv;
    tv.tv_mode = true;
    tv.settings.menu_animations = false;
    tv.tv_mode_notice_until_ms = 3000;
    gb::ui::UIState ui;
    ui.screen = Screen::InputSetup;
    ui.show_diagnostics = false;
    ui.needs_redraw = false;
    UpdateTvModeState(ui, tv, 3000);
    Expect(ui.needs_redraw && !tv.tv_mode_notice_until_ms, "TV timeout requests a clean idle frame");
    gb::platform::EvdevDeviceInfo pad{.path="/dev/input/event0", .name="USB gamepad           ",
        .bus="usb", .bus_type=BUS_USB, .vendor=0x081f, .product=0xe401, .is_gamepad=true,
        .joypad_index=-1, .directions_on_xy=true, .usb_snes_layout=true};
    tv.tv_mode_notice_until_ms = 8000;
    tv.input_devices = {pad};
    UpdateTvModeState(ui, tv, 3500);
    Expect(tv.tv_external_controller && !tv.tv_mode_notice_until_ms,
           "late USB gamepad removes plug-in banner before joydev appears");
    tv.input_devices.clear();
    UpdateTvModeState(ui, tv, 4000);
    Expect(!tv.tv_external_controller && tv.tv_mode_notice_until_ms == 7000, "unplug notice is temporary");
    pad.joypad_index = 1;
    tv.input_devices = {pad};
    UpdateTvModeState(ui, tv, 4500);
    auto selected = SelectRetroArchInput(tv, RetroArchInputUse::Menu);
    Expect(selected.indices == std::vector<int>{0}, "TV udev can have a single pad on js1");
    Args local = args;
    local.settings_path = (dir / "usb-controls.json").string();
    local.active_input_path = (dir / "active-test.cfg").string();
    fs::copy_file("config/retroarch-tv-input.cfg", dir / "retroarch-tv-input.cfg");
    tv.last_input_device = pad.name;
    tv.last_input_path = pad.path;
    tv.last_input_bus_type = pad.bus_type;
    tv.last_input_vendor = pad.vendor;
    tv.last_input_product = pad.product;
    tv.last_input_has_id = true;
    tv.last_input_raw_type = EV_KEY;
    tv.last_input_raw_code = BTN_THUMB;
    auto event = [&](Button b, unsigned short type, unsigned short code, int value,
                     const std::string& binding, int hold=80) {
      return gb::platform::InputEvent{.button=b,.device_name=pad.name,.device_path=pad.path,
          .bus_type=pad.bus_type,.vendor=pad.vendor,.product=pad.product,.raw_type=type,
          .raw_code=code,.raw_value=value,.hold_ms=hold,.retroarch_joypad_index=1,
          .retroarch_binding=binding};
    };
    auto release = event(Button::A, EV_KEY, BTN_THUMB, 0, "btn:1");
    const auto capture = [&](const auto& e) {
      Expect(HandleCaptureInputEvent(e, ui, tv, local), "capture consumes the physical input");
    };
    const auto begin = [&] {
      HandleButton(Button::A, ui, tv, db, local);
      Expect(tv.input_capture_active && CaptureOrder(tv).size() == 12, "SNES compact setup");
      capture(release);
      Expect(tv.input_capture_step == 0 && !tv.input_capture_arming, "opening press is ignored");
    };
    SavePreview(previews, "tv-usb-idle", ui, tv);
    begin();
    capture(event(Button::Up, EV_ABS, ABS_Y, -1, "axis:-1"));
    capture(event(Button::A, EV_KEY, BTN_THUMB, 0, "btn:1", 3100));
    Expect(!tv.input_capture_active && tv.input_profiles.empty() && !fs::exists(local.settings_path),
        "cancel leaves saved preferences unchanged");
    begin();
    SavePreview(previews, "tv-usb-map", ui, tv);
    capture(event(Button::Up, EV_ABS, ABS_Y, -1, "axis:-1"));
    capture(event(Button::Down, EV_ABS, ABS_Y, 1, "axis:+1"));
    capture(event(Button::Left, EV_ABS, ABS_X, -1, "axis:-0"));
    capture(event(Button::Right, EV_ABS, ABS_X, 1, "axis:+0"));
    for (int n : {2, 1, 0, 3, 4, 5, 9, 8}) {
      Expect(!fs::exists(local.settings_path), "only commit a complete remap");
      capture(event(gb::platform::kUsbSnesButtons[n], EV_KEY, BTN_TRIGGER + n, 0, "btn:" + std::to_string(n)));
    }
    Expect(!tv.input_capture_active && tv.status == "Remap saved", "pad saved after Select");
    gb::core::RuntimeSettings loaded;
    std::string err;
    Expect(gb::core::LoadRuntimeSettings(local.settings_path,loaded,err), "read saved USB remap");
    tv.input_profiles = ParseInputProfiles(loaded.input_profiles);
    Expect(ApplyInputMapping(tv,release,Screen::Tools) == Button::B, "USB keycode restored after reload");
    release.product++;
    Expect(ApplyInputMapping(tv,release,Screen::Tools) == Button::A, "different USB ID stays independent");
    std::ifstream active(local.active_input_path);
    std::string cfg((std::istreambuf_iterator<char>(active)), {});
    for (auto key : {"input_player1_up_axis = \"-1\"","input_player1_left_axis = \"-0\"",
                     "input_player1_a_btn = \"2\"","input_player1_b_btn = \"1\"",
                     "input_enable_hotkey_btn = \"8\"","input_exit_emulator_btn = \"9\"",
                     "input_player1_joypad_index = \"0\"","input_joypad_driver = \"udev\""}) {
      Expect(cfg.find(key) != std::string::npos, key);
    }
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
  {
    LibraryState wifi;
    gb::ui::UIState screen;
    auto push = [&](Button b) { HandleButton(b, screen, wifi, db, args); };
    wifi.setup.Open(dir / "pending-net");
    screen.screen = Screen::Setup;
    push(Button::A);
    push(Button::A);
    std::promise<std::pair<WifiState, std::string>> refresh;
    wifi.wifi_work = refresh.get_future();
    WifiState first_refresh;
    first_refresh.pending_wifi_action = PendingWifiAction::RefreshStatus;
    first_refresh.wifi_last_status_ms = gb::core::NowMs();
    refresh.set_value({first_refresh, {}});
    PollWifi(wifi, screen);
    Expect(wifi.wifi_selected == 2 && wifi.status == "Choose your wireless region",
           "first setup highlights the country selector without forcing a network connection");
    using namespace gb::ui::screens;
    const auto& countries = WifiCountries();
    const int us = WifiCountryIndex("US"), ca = WifiCountryIndex("CA");
    Expect(us >= 0 && ca >= 0 && countries[us].name == "United States" &&
               countries[ca].name == "Canada" && WifiCountryIndex("ZZ") == -1 &&
               std::is_sorted(countries.begin(), countries.end(),
                              [](const auto& a, const auto& b) { return a.name < b.name; }),
           "Wi-Fi offers named countries in alphabetical order");
    push(Button::A);
    Expect(wifi.wifi_view == WifiView::Country && wifi.wifi_selected == us &&
               wifi.wifi_country.empty() && wifi.pending_wifi_action == PendingWifiAction::None,
           "unconfigured Wi-Fi suggests US without applying it");
    push(Button::Left);
    Expect(wifi.wifi_selected == us - kWifiCountryRows, "page left skips one screen");
    push(Button::Right); push(Button::Down); push(Button::Up); push(Button::A);
    Expect(wifi.wifi_country_entry == "US" && wifi.pending_wifi_action == PendingWifiAction::SetCountry,
           "selecting the suggested country queues US");
    wifi.pending_wifi_action = PendingWifiAction::None;
    wifi.wifi_country = "CA";
    push(Button::A);
    Expect(wifi.wifi_selected == ca, "a configured country takes priority over US");
    push(Button::Down); push(Button::X); push(Button::A); push(Button::B);
    Expect(wifi.wifi_view == WifiView::Country && wifi.wifi_selected == ca + 1 &&
               wifi.wifi_country_entry.empty(), "cancel manual entry returns to the same country");
    push(Button::B);
    Expect(wifi.wifi_selected == 2 && wifi.wifi_country == "CA" && wifi.wifi_view == WifiView::Overview,
           "cancel preserves the existing country");
    push(Button::A); push(Button::X); push(Button::Left); push(Button::A); push(Button::A); push(Button::X);
    Expect(wifi.wifi_view == WifiView::CountryCode && wifi.wifi_country_entry == "ZZ" &&
               wifi.pending_wifi_action == PendingWifiAction::None, "reject an unknown two-letter code");
    push(Button::Y); push(Button::Right); push(Button::A); push(Button::X);
    Expect(wifi.wifi_country_entry == "ZA" && wifi.pending_wifi_action == PendingWifiAction::SetCountry,
           "manual entry can correct and submit a valid country code");
    wifi.wifi_selected = 0;
    wifi.pending_wifi_action = PendingWifiAction::None;
    wifi.wifi_view = gb::ui::screens::WifiView::Networks;
    wifi.wifi_networks = {{"One", "", 90, WifiSecurity::Password}, {"Two", "", 70, WifiSecurity::Password}};
    push(Button::Down); push(Button::A); push(Button::Left); push(Button::A); push(Button::B);
    Expect(wifi.wifi_selected == 1 && wifi.wifi_password.empty(),
           "leaving password entry restores selected SSID");
    push(Button::A); push(Button::Down); push(Button::A); push(Button::X);
    Expect(wifi.wifi_selected == 1 && wifi.pending_wifi_action == PendingWifiAction::Connect,
           "failed join can retry the same network");
    std::promise<std::pair<WifiState, std::string>> joining;
    wifi.wifi_work = joining.get_future();
    wifi.pending_wifi_action = PendingWifiAction::None;
    PollWifi(wifi, screen);
    push(Button::B); push(Button::B);
    Expect(screen.screen == Screen::Setup && wifi.wifi_password.empty(), "can leave during a slow join");
    joining.set_value({WifiState{}, "late status"});
    PollWifi(wifi, screen);
    Expect(wifi.status.empty() && !wifi.wifi_work.valid(), "late join cannot overwrite setup");
  }
  {
    // Intercept the timeout wrapper. Drive the real scan, password keyboard,
    // nmcli command paths and asynchronous worker without touching any radio.
    const std::string old_path = std::getenv("PATH");
    const auto commands = dir / "wifi-commands";
    fs::create_directories(commands);
    std::ofstream(commands / "timeout") << R"sh(#!/bin/sh
cd "${0%/*}" || exit 1
ssid=Previous
if test -f joined; then ssid=Chosen; fi
case "$*" in
  *"iw reg get"*) echo 'country US: DFS-FCC' ;;
  *"WIFI general"*) echo enabled ;;
  *"device show wlan0"*)
    echo 'GENERAL.STATE:100 (connected)'
    echo 'GENERAL.CONNECTION:Network profile'
    echo 'IP4.ADDRESS[1]:192.0.2.5/24' ;;
  *"ACTIVE,SSID,SIGNAL"*) echo "yes:$ssid:85" ;;
  *"radio wifi on"*) ;;
  *"SSID,SIGNAL,SECURITY"*) echo 'Chosen:85:WPA2::test-bssid' ;;
  *"--ask device wifi connect test-bssid ifname wlan0"*)
    read -r input
    if test "$input" = b; then echo ok > joined
    elif test "$input" = a; then echo 'secrets were required'; exit 4
    else exit 0
    fi ;;
  *) exit 9 ;;
esac
)sh";
    fs::permissions(commands / "timeout", fs::perms::owner_all);
    setenv("PATH", commands.c_str(), 1);
    LibraryState wifi;
    gb::ui::UIState menu;
    menu.show_diagnostics = false;
    const auto press = [&](Button b) { HandleButton(b, menu, wifi, db, args); };
    const auto finish = [&] {
      PollWifi(wifi, menu);
      if (wifi.wifi_work.valid()) wifi.wifi_work.wait();
      PollWifi(wifi, menu);
    };
    wifi.setup.Open(dir / "first-join");
    menu.screen = Screen::Setup;
    press(Button::A);
    press(Button::A);
    finish();
    Expect(menu.screen == Screen::Wifi && wifi.wifi_connection.ssid == "Previous" &&
           !wifi.wifi_success_until_ms, "already online does not skip network choice");
    press(Button::A); finish();
    press(Button::A); press(Button::A); press(Button::X); finish();
    Expect(menu.screen == Screen::Wifi && wifi.status == "Check the network password" &&
           !wifi.wifi_success_until_ms && wifi.wifi_password.empty(), "bad credentials allow retry");
    press(Button::A); press(Button::Left); press(Button::A); press(Button::X); finish();
    Expect(menu.screen == Screen::Wifi && !wifi.wifi_success_until_ms &&
           wifi.wifi_connection.ssid == "Previous", "successful command with wrong SSID stays in setup");
    press(Button::A); press(Button::Right); press(Button::A); press(Button::X); finish();
    Expect(wifi.wifi_success_until_ms && menu.screen == Screen::Wifi &&
           wifi.status.starts_with("Wi-Fi connected") && wifi.wifi_connection.ssid == "Chosen",
           "successful retry shows the chosen connection");
    SavePreview(previews, "rc5-wifi-success", menu, wifi);
    const auto advance = wifi.wifi_success_until_ms;
    PollWifi(wifi, menu, advance - 1);
    Expect(menu.screen == Screen::Wifi, "success stays readable");
    PollWifi(wifi, menu, advance);
    std::string step;
    std::ifstream(dir / "first-join/setup-v1") >> step;
    Expect(menu.screen == Screen::Setup && step == "time", "auto-advance persists next setup step");
    SavePreview(previews, "rc5-wifi-next", menu, wifi);
    press(Button::B); press(Button::Down); press(Button::A); finish();
    press(Button::A); finish();
    if (!wifi.wifi_networks.empty()) wifi.wifi_networks.front().active = true;
    press(Button::A); finish();
    Expect(wifi.wifi_success_until_ms != 0, "choosing the connected network advances too");
    press(Button::B);
    Expect(menu.screen == Screen::Setup && !wifi.wifi_success_until_ms,
           "B clears an in-progress success timer");
    LibraryState standalone;
    menu.screen = Screen::Tools;
    HandleButton(Button::Down, menu, standalone, db, args);
    HandleButton(Button::A, menu, standalone, db, args);
    for (int stage = 0; stage < 3; ++stage) {
      PollWifi(standalone, menu);
      if (standalone.wifi_work.valid()) standalone.wifi_work.wait();
      PollWifi(standalone, menu);
      if (stage == 0) HandleButton(Button::A, menu, standalone, db, args);
      if (stage == 1)
        for (auto b : {Button::A, Button::Right, Button::A, Button::X})
          HandleButton(b, menu, standalone, db, args);
    }
    Expect(menu.screen == Screen::Wifi && standalone.wifi_joined &&
           !standalone.wifi_success_until_ms && !standalone.setup.Active(), "Tools stays in Wi-Fi");
    HandleButton(Button::B, menu, standalone, db, args);
    Expect(menu.screen == Screen::Tools, "standalone Wi-Fi returns to Tools");
    setenv("PATH", old_path.c_str(), 1);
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
  Expect(lib.systems.size() == 1 && lib.systems.front().id == "snes", "empty systems stay off the carousel");
  {
    const auto rom = dir / "demo.gb";
    std::ofstream(rom) << "rom";
    Expect(db.UpsertGame({.system_id="gb", .library_root=dir.string(), .path=rom.string(),
        .filename="demo.gb", .title="Demo", .sort_title="demo", .size_bytes=3}), "add first GB game");
    LoadSystems(db, lib);
    Expect(lib.systems.size() == 2 && lib.systems[lib.system_selected].id == "snes",
           "first GB game adds its system without moving the selection");
    std::vector<gb::db::GameSummary> games;
    bool hidden = false;
    Expect(db.ListGamesBySystem("gb", false, games) && games.size() == 1 &&
           db.ToggleGameHidden(games.front().id, hidden) && hidden, "hide the only GB game");
    LoadSystems(db, lib);
    Expect(lib.systems.size() == 1 && lib.system_selected == 0, "empty hidden system disappears");
    lib.settings.show_hidden_games = true;
    LoadSystems(db, lib);
    Expect(lib.systems.size() == 2 && lib.systems.front().game_count == 1,
           "show hidden restores system and count");
    lib.settings.show_hidden_games = false;
    Expect(!games.empty() && db.ToggleGameHidden(games.front().id, hidden) && !hidden, "unhide GB game");
    LoadSystems(db, lib);
    Expect(CoreMatchesSystem("gbc", "mgba_libretro.so") &&
           CoreMatchesSystem("genesis", "clownmdemu_libretro.so") &&
           !CoreMatchesSystem("nes", "bsnes_mercury_performance_libretro.so"), "filter core choices");
  }
  lib.system_artwork_dir = (dir / "system-art").string();
  auto cards = BuildSystemCards(lib);
  Expect(cards.size() == lib.systems.size(), "bundled art does not add systems");
  for (std::size_t i = 0; i < lib.systems.size(); ++i) {
    if (lib.systems[i].id != "snes") continue;
    Expect(fs::is_regular_file(cards[i].icon_path) && !fs::exists(cards[i].logo_path),
           "bundled console uses a text label without custom artwork");
    fs::create_directories(lib.system_artwork_dir);
    const auto custom = fs::path(lib.system_artwork_dir) / "snes-logo.png";
    fs::copy_file(cards[i].icon_path, custom);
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
    Args options = args;
    options.settings_path = (dir / "options.json").string();
    LibraryState prefs;
    prefs.settings.show_diagnostics = false;
    prefs.settings.preferred_input_device = "Keep my controller";
    prefs.settings.input_profiles = "preserved";
    gb::ui::UIState screen;
    screen.show_diagnostics = false;
    screen.home_selected = gb::ui::HomeIndex(gb::ui::HomeItem::Settings);
    const auto press = [&](Button b) { HandleButton(b, screen, prefs, db, options); };
    press(Button::A);
    const auto rows = BuildSettingsRows(prefs);
    Expect(screen.screen == Screen::Settings &&
           std::find(rows.begin(), rows.end(), "Input Setup") == rows.end() &&
           prefs.settings.screensaver_minutes == 3, "Settings has default idle delay and no duplicate input setup");
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
      if (rows[i] == "Screensaver: 3 min") {
        for (auto delay : {5, 10, 0, 1, 3, 5}) {
          press(Button::A);
          Expect(prefs.settings.screensaver_minutes == delay, "cycle through every screensaver delay");
        }
      }
      press(Button::X);
      Expect(prefs.status == "settings saved" && screen.screen == Screen::Settings &&
             prefs.settings_selected == i, "X saves from any row and preserves focus");
      if (i == 0) SavePreview(previews, "rc5-settings-top", screen, prefs);
      else if (i + 1 == static_cast<int>(rows.size()))
        SavePreview(previews, "rc5-settings-bottom", screen, prefs);
      press(Button::Down);
    }
    gb::core::RuntimeSettings persisted;
    std::string error;
    Expect(gb::core::LoadRuntimeSettings(options.settings_path, persisted, error) &&
           persisted.screensaver_minutes == 5 && persisted.input_profiles == "preserved" &&
           persisted.preferred_input_device == "Keep my controller", "settings save preserves input preferences");
    press(Button::A); press(Button::B);
    Expect(screen.screen == Screen::Home && !prefs.settings.show_diagnostics && !screen.show_diagnostics,
           "Back discards unsaved changes");
    press(Button::A); press(Button::A); press(Button::Up); press(Button::A);
    Expect(screen.screen == Screen::Settings && prefs.status == "settings saved" &&
           gb::core::LoadRuntimeSettings(options.settings_path, persisted, error) && persisted.show_diagnostics,
           "Save Settings row still commits");
  }
  {
    LibraryState handheld;
    handheld.settings.menu_sounds = false;
    Args options = args;
    options.settings_path = (dir / "north.json").string();
    int poll = 0;
    RunUiLoop([&](gb::platform::InputFrame& input, int) {
        if (++poll == 1) input.pressed = {Button::Up, Button::A, Button::A};
        else if (poll < 4) {
          Expect(!fs::exists(options.settings_path), "GameBird West does not save settings");
          gb::platform::InputEvent key;
          key.device_name = "GameBird Controls";
          key.raw_type = EV_KEY;
          key.raw_value = 1;
          key.raw_code = poll == 2 ? BTN_WEST : BTN_NORTH;
          key.button = poll == 2 ? Button::X : Button::Y;
          input.events.push_back(key);
        } else input.quit_requested = true;
        return true;
      }, [](const gb::render::Surface240&) {}, [](int, std::string&) { return 0; },
      [](std::string&) { return 0; }, nullptr, db, handheld, options);
    Expect(fs::exists(options.settings_path) && handheld.status == "settings saved",
           "GameBird physical X (North) saves via the evdev dispatch path");
    gb::platform::InputEvent key;
    key.raw_type = EV_KEY;
    for (const auto menu : {Screen::Settings, Screen::Setup, Screen::InputSetup, Screen::InputTest,
                            Screen::Wifi, Screen::NetworkAccess}) {
      key.device_name = "GameBird Controls";
      key.raw_code = BTN_WEST;
      key.button = Button::X;
      Expect(ApplyInputMapping(handheld, key, menu) == Button::Y, "printed Y is west");
      key.raw_code = BTN_NORTH;
      key.button = Button::Y;
      Expect(ApplyInputMapping(handheld, key, menu) == Button::X, "printed X is north");
      key.device_name = "External controller";
      Expect(ApplyInputMapping(handheld, key, menu) == Button::Y, "external controller retains generic layout");
      key.device_name = "GameBird Controls";
      InputProfile binding;
      binding.device_match_lower = "gamebird controls";
      binding.keycode_to_target[BTN_NORTH] = Button::L;
      handheld.input_profiles = {binding};
      Expect(ApplyInputMapping(handheld, key, menu) == Button::L, "explicit user remaps take priority");
      auto& saved = handheld.input_profiles.front();
      saved.keycode_to_target.clear();
      saved.source_to_target[ButtonIndex(Button::Y)] = Button::R;
      Expect(ApplyInputMapping(handheld, key, menu) == Button::R, "previous controller bindings still apply");
      handheld.input_profiles.clear();
    }
    gb::ui::UIState capture;
    capture.screen = Screen::InputSetup;
    handheld.input_capture_active = true;
    key.device_path = "/dev/input/event1";
    // Stop before release, which writes the device's live RetroArch profile.
    key.raw_value = 1;
    Expect(HandleCaptureInputEvent(key, capture, handheld, options) &&
           handheld.input_capture_device == key.device_name && handheld.input_capture_step == 0 &&
           key.button == Button::Y && key.raw_code == BTN_NORTH,
           "remap capture consumes the original evdev press before UI mapping");
  }
  {
    LibraryState tools;
    tools.settings.menu_sounds = false;
    gb::ui::UIState screen;
    screen.show_diagnostics = false;
    screen.home_selected = gb::ui::HomeIndex(gb::ui::HomeItem::Tools);
    Args local = args;
    local.settings_path = (dir / "tools-settings.json").string();
    const auto press = [&](Button b) { HandleButton(b, screen, tools, db, local); };
    press(Button::A);
    Expect(screen.screen == Screen::Tools && BuildToolsRows(tools) == std::vector<std::string>{
        "System Update", "Wi-Fi", "Bluetooth Devices", "Bluetooth Pads: AUTO", "Input Setup",
        "Network Access", "RetroArch Menu", "Rescan Library", "Refresh Artwork",
        "Identify Metadata", "Run Queued Jobs", "Export Diagnostics", "Exit to Console"},
        "Tools display order and labels");
    SavePreview(previews, "rc5-tools-top", screen, tools);
    press(Button::A);
    Expect(screen.screen == Screen::Update && tools.update_action_pending, "System Update checks for updates");
    tools.update_action_pending = false;
    tools.update_status.phase = "CURRENT";
    tools.game_updates.task = GameUpdates::Task::Idle;
    press(Button::B);
    press(Button::Down); press(Button::Down); press(Button::A);
    Expect(screen.screen == Screen::Bluetooth &&
           tools.pending_bluetooth_action == PendingBluetoothAction::RefreshBoth, "Bluetooth opens device scan");
    tools.pending_bluetooth_action = PendingBluetoothAction::None;
    press(Button::B); press(Button::Down); press(Button::A);
    Expect(!tools.settings.enable_bluetooth_gamepads && BuildToolsRows(tools)[tools.tools_selected] ==
           "Bluetooth Pads: OFF", "Bluetooth Pads switches off");
    press(Button::A); press(Button::Down); press(Button::A);
    Expect(tools.settings.enable_bluetooth_gamepads && screen.screen == Screen::InputSetup,
           "Bluetooth Pads switches back to AUTO and Input Setup opens from Tools");
    press(Button::Y); press(Button::Select);
    Expect(screen.screen == Screen::InputSetup, "Input Test returns to Input Setup");
    press(Button::B);
    Expect(screen.screen == Screen::Tools && BuildToolsRows(tools)[tools.tools_selected] == "Input Setup",
           "B returns to same Tools row");
    press(Button::Down); press(Button::Down); press(Button::A);
    Expect(tools.pending_launch_retroarch_menu && screen.screen == Screen::Tools, "queue RetroArch menu");
    tools.pending_launch_retroarch_menu = false;
    press(Button::B); press(Button::A);
    for (int i = 0; i < 6; ++i) press(Button::Down);
    press(Button::A); SavePreview(previews, "rc5-tools-confirm", screen, tools);
    Expect(tools.tools_exit_confirm && screen.running, "Exit to Console asks first");
    press(Button::B);
    Expect(!tools.tools_exit_confirm && !tools.console_requested && screen.running && screen.screen == Screen::Tools,
           "cancel leaves Tools active");
    press(Button::A); press(Button::Up);
    Expect(!tools.tools_exit_confirm && screen.running, "moving away cancels confirmation");
    press(Button::Down); press(Button::A); press(Button::A);
    Expect(!screen.running && tools.console_requested, "explicit confirmation exits to console");
  }
  {
    // Each slow job runs through the busy frame and deferred dispatch, using
    // only a temporary catalog, directory and offline artwork provider.
    Args local = args;
    const auto fixture = dir / "deferred";
    fs::create_directories(fixture / "systems");
    fs::create_directories(fixture / "roms");
    local.db_path = (fixture / "catalog.db").string();
    local.defaults_json = (fixture / "defaults.json").string();
    local.systems_dir = (fixture / "systems").string();
    std::ofstream(local.defaults_json) << "{\"library\":{\"roots\":[\"" << (fixture / "roms").string() << "\"]}}";
    std::ofstream(fixture / "systems/gb.json")
        << R"({"id":"gb","name":"Game Boy","rom_extensions":[".gb"],"launch_type":"exec","launch_template":"{rom_path}"})";
    std::ofstream(fixture / "roms/fixture.gb") << "synthetic";
    gb::db::Database jobs;
    Expect(jobs.Open(local.db_path) && jobs.InitSchema(), "isolated job catalog");
    const std::vector<std::pair<ToolAction, std::string>> expected = {
        {ToolAction::RescanLibrary, "scan 1 ok"}, {ToolAction::RefreshArtwork, "artwork refresh complete"},
        {ToolAction::IdentifyMetadata, "jobs ok=1 err=0"}, {ToolAction::RunQueuedJobs, "ran jobs ok=1 err=0"}};
    for (const auto& [action, result] : expected) {
      LibraryState job;
      job.db_ready = true;
      job.settings.menu_sounds = false;
      job.settings.scrape_provider = "none";
      gb::ui::UIState screen;
      screen.screen = Screen::Tools;
      if (action == ToolAction::RunQueuedJobs) jobs.EnqueueJob("identify", "{}");
      for (size_t i = 0; i < std::size(kTools) && kTools[job.tools_selected].action != action; ++i)
        HandleButton(Button::Down, screen, job, jobs, local);
      HandleButton(Button::A, screen, job, jobs, local);
      Expect(job.pending_tool_action == action && job.status.ends_with("..."), "job queues feedback");
      HandleButton(Button::B, screen, job, jobs, local);
      Expect(screen.screen == Screen::Tools, "pending tool blocks accidental input");
      job.tools_selected = 0;  // Simulate UI cursor changes after queueing.
      int polls = 0;
      RunUiLoop([&](gb::platform::InputFrame& input, int) {
          if (++polls > 1) input.quit_requested = true;
          return false;
        }, [](const gb::render::Surface240&) {}, [](int, std::string&) { return 0; },
        [](std::string&) { return 0; }, nullptr, jobs, job, local);
      Expect(job.status == result && !job.pending_tool_action, "deferred action runs by ID, independent of cursor");
    }
  }
  {
    LibraryState tool_lib;
    tool_lib.settings.menu_sounds = false;
    gb::ui::UIState tool_ui;
    tool_ui.screen = Screen::Tools;
    const auto rows = BuildToolsRows(tool_lib);
    tool_lib.tools_selected = std::find(rows.begin(), rows.end(), "Export Diagnostics") - rows.begin();
    HandleButton(Button::A, tool_ui, tool_lib, db, args);
    Expect(tool_lib.pending_tool_action == ToolAction::ExportDiagnostics && tool_lib.status == "Exporting diagnostics...",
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
    Expect(menus.settings_selected == 7 && !menus.settings.menu_animations &&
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
  SavePreview(previews, "rc5-back-from-options", ui, lib);
  {
    LibraryState browser;
    browser.settings.show_diagnostics = false;
    browser.status = "Game launch options";
    for (int n = 1; n <= 3; ++n) {
      browser.games.push_back(lib.games[n - 1]);
      const auto [titles, center] = GameBrowserWindow(browser);
      Expect(titles.size() == static_cast<size_t>(n) && titles[center] == "Chrono Trigger",
             "carousel centers first title");
      if (n > 1) Expect(titles.front() == browser.games.back().title, "first previous wraps");
      if (n > 2) Expect(titles.back() == "Super Metroid", "first next title");
      SavePreview(previews, n == 1 ? "rc5-one-game" : n == 2 ? "rc5-two-games" : "rc5-three-games",
                  ui, browser);
      HandleButton(Button::Up, ui, browser, db, args);
      Expect(browser.game_selected == n - 1, "carousel wraps from first to last");
      const auto [end, last] = GameBrowserWindow(browser);
      Expect(end[(last + 1) % n] == "Chrono Trigger", "last next wraps to first");
      HandleButton(Button::Down, ui, browser, db, args);
      Expect(browser.game_selected == 0, "carousel wraps from last to first");
    }
    gb::render::Surface240 clean, stale;
    DrawScreen(stale, ui, gb::render::DefaultTheme(), 100, browser);
    browser.status.clear();
    DrawScreen(clean, ui, gb::render::DefaultTheme(), 100, browser);
    Expect(std::equal(clean.Pixels() + 199 * 240, clean.Pixels() + 208 * 240,
                      stale.Pixels() + 199 * 240), "old menu status never covers the next game's name");
  }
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
  {
    using gb::ui::HomeIndex;
    using gb::ui::HomeItem;
    for (auto where : {HomeItem::Favorites, HomeItem::Recent, HomeItem::Favorites}) {
      press(Button::B); press(Button::B);
      ui.home_selected = HomeIndex(where); press(Button::A);
      Expect(ui.screen == Screen::GameList && lib.games.size() == 1 &&
             lib.games[lib.game_selected].id == metroid, "saved lists keep their own games");
      std::string error;
      Expect(gb::core::SaveBrowseState(args.db_path, lib.browse, error), "save entered game list");
      LibraryState reboot;
      reboot.db_ready = true;
      LoadSystems(db, reboot);
      RestoreBrowse(args, db, reboot);
      gb::ui::UIState home;
      home.home_selected = HomeIndex(HomeItem::Browse);
      HandleButton(Button::A, home, reboot, db, args);
      Expect(home.screen == Screen::Systems && reboot.game_list_view == GameListView::System &&
             reboot.systems[reboot.system_selected].id == "snes", "Browse after reboot opens remembered system");
      HandleButton(Button::A, home, reboot, db, args);
      Expect(reboot.games.size() == 4 && reboot.games[reboot.game_selected].id == metroid,
             "reboot preserves per-system game IDs");
      if (where == HomeItem::Favorites) { press(Button::Start); choose(GameAction::Home); }
      else press(Button::B);
      Expect(ui.screen == Screen::Home, "saved list returns to main menu");
      ui.home_selected = HomeIndex(HomeItem::Browse); press(Button::A);
      Expect(ui.screen == Screen::Systems && lib.browse.view == "system" &&
             lib.browse.selected_games["favorites"] == metroid, "Browse ignores prior list, preserving cursor");
      press(Button::A);
      Expect(lib.games.size() == 4 && lib.games[lib.game_selected].id == metroid &&
             lib.games[lib.game_selected].is_favorite, "system keeps its own selection and favorite");
    }
  }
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
  {
    // First boot on the handheld and a second boot with the same writable data.
    Args device = args;
    device.presenter = "fbdev";
    device.db_path = (dir / "handheld/catalog.db").string();
    fs::create_directories(dir / "handheld");
    for (const bool first : {true, false}) {
      LibraryState boot;
      boot.settings.menu_sounds = false;
      int frames = 0;
      RunUiLoop([&](gb::platform::InputFrame& input, int) {
          if (++frames == 1) {
            Expect(boot.setup.Active() == first, "only the first handheld boot enters setup");
            if (first) input.pressed = {Button::B};
          } else input.quit_requested = true;
          return true;
        }, [](const gb::render::Surface240&) {}, [](int, std::string&) { return 0; },
        [](std::string&) { return 0; }, nullptr, db, boot, device);
      Expect(!boot.setup.Active(), "skip returns to shell");
    }
    LibraryState owner;
    auto menu = gb::ui::UIState{};
    menu.show_diagnostics = false;
    menu.screen = Screen::Settings;
    auto push = [&](Button b) { HandleButton(b, menu, owner, db, device); };
    const auto settings = BuildSettingsRows(owner);
    owner.settings_selected = std::find(settings.begin(), settings.end(), "First-time setup") - settings.begin();
    SavePreview(previews, "13-setup-settings", menu, owner);
    push(Button::A);
    Expect(menu.screen == Screen::Setup && owner.setup.Replaying(), "settings reopens setup");
    push(Button::A);
    push(Button::A);
    Expect(menu.screen == Screen::Wifi && owner.pending_wifi_action == PendingWifiAction::RefreshStatus,
           "setup opens normal Wi-Fi controls");
    owner.wifi_connection.connected = true;
    push(Button::B);
    Expect(menu.screen == Screen::Setup && owner.pending_wifi_action == PendingWifiAction::None,
           "Wi-Fi returns to setup and clears pending work");
    push(Button::A);
    push(Button::Down); push(Button::A);
    push(Button::Down); push(Button::A);
    push(Button::A);
    Expect(menu.screen == Screen::Nest && owner.nest, "setup opens Nest parental controls");
    const auto drain = [&] {
      for (int n = 0; n < 2000 && owner.nest->Busy(); ++n) {
        PollNest(db, owner, menu, device);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
      Expect(!owner.nest->Busy(), "PIN worker finishes offline");
    };
    drain();
    SavePreview(previews, "14-setup-filter", menu, owner);
    push(Button::A);
    push(Button::B);
    push(Button::A);
    push(Button::Up); push(Button::A);
    push(Button::Up); push(Button::A);
    drain();
    Expect(owner.nest->FamilyFilterEnabled(), "setting and confirming a PIN works in setup");
    push(Button::Start);
    Expect(menu.screen == Screen::Setup, "family shortcut routes back without showing catalog");
    drain();
    push(Button::A); push(Button::A);
    Expect(menu.screen == Screen::Settings && !owner.setup.Active(), "manual setup finishes in settings");
    push(Button::A); push(Button::B);
    gb::nest::Service locked(NestConfig(device));
    Expect(locked.ParentalLocked() && locked.VerifyPin("1000"), "replay preserves and relocks PIN");
    menu.screen = Screen::Tools;
    const auto tools = BuildToolsRows(owner);
    owner.tools_selected = std::find(tools.begin(), tools.end(), "Network Access") - tools.begin();
    SavePreview(previews, "15-tools-access", menu, owner);
    push(Button::A);
    Expect(menu.screen == Screen::NetworkAccess, "Tools opens sharing panel");
    push(Button::B);
    Expect(menu.screen == Screen::Tools, "Back leaves panel during initial status check");
    owner.tools_selected = 0;
    push(Button::Up);
    Expect(owner.tools_selected == static_cast<int>(tools.size()) - 1, "tools wraps to console exit");
    push(Button::A);
    Expect(owner.tools_exit_confirm && menu.running, "console exit still needs confirmation");
    push(Button::B);
  }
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
  {
    LibraryState updater;
    updater.db_ready = true;
    gb::ui::UIState screen;
    screen.show_diagnostics = false;
    screen.screen = Screen::Home;
    const auto server = dir / "api";
    fs::create_directories(server / "game");
    const auto package = nest_fixture::Zip({
        {"game.json", R"({"format_version":1,"runtime":"python3","entrypoint":"main.py"})"},
        {"main.py", "print('new release')"}});
    std::ofstream(dir / "release.zip", std::ios::binary) << package;
    auto release = [&](const std::string& version, const std::string& slug) {
      std::ofstream(server / "catalog")
          << R"({"games":[{"id":"new-game","title":"Uninstalled","version":"9.0"},)"
          << R"({"id":"123","slug":"test-game","title":"Test Game!","version":")" << version << R"("}]})";
      std::ofstream(server / "game/test-game")
          << R"({"id":"123","slug":")" << slug << R"(","title":"Test Game!","version":")" << version
          << R"(","download":{"version":")" << version << R"(","path":"release.zip","size_bytes":)"
          << package.size() << R"(,"sha256":")" << nest_fixture::Hash(package) << R"("}})";
    };
    auto finish_games = [&] {
      for (int i = 0; i < 2000 && updater.game_updates.task != GameUpdates::Task::Idle; ++i) {
        PollNest(db, updater, screen, args);
        PollGameUpdates(updater, screen, args);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
      Expect(updater.game_updates.task == GameUpdates::Task::Idle, "Nest update job completed");
    };
    release("2.0", "test-game");
    const auto scheduled = update_status("phase=CURRENT\noperation_id=timer-1\n");
    ApplyUpdateStatus(updater, scheduled);
    finish_games();
    Expect(updater.game_updates.offers.size() == 1 && updater.update_notice_announced &&
        BuildToolsRows(updater).front() == "System Update [READY]",
        "timer check announces installed game updates even with a current system");
    ApplyUpdateStatus(updater, scheduled);
    Expect(!UpdaterBusy(updater) && updater.nest->Installed().at("test-game").installed_version == "1.0.0",
        "status polls neither repeat checks nor install without approval");
    screen.screen = Screen::Update;
    SavePreview(previews, "13-games-ready", screen, updater);
    HandleButton(Button::A, screen, updater, db, args);
    HandleButton(Button::B, screen, updater, db, args);
    Expect(UpdaterBusy(updater) && screen.screen == Screen::Update, "cannot leave during a package replacement");
    finish_games();
    Expect(updater.game_updates.installed == 1 && !UpdatesAvailable(updater) &&
        updater.nest->Installed().at("test-game").installed_version == "2.0" &&
        !updater.update_action_pending && !updater.update_start_result.valid(),
        "game-only install commits without a privileged update or restart");
    SavePreview(previews, "14-games-updated", screen, updater);

    release("3.0", "wrong-game");
    ApplyUpdateStatus(updater, update_status("phase=UPDATE AVAILABLE\noperation_id=timer-2\nos_updates=4\nshell_update=1\n"));
    finish_games();
    SavePreview(previews, "15-mixed-ready", screen, updater);
    HandleButton(Button::A, screen, updater, db, args);
    finish_games();
    Expect(!updater.game_updates.error.empty() && !updater.update_action_pending &&
        updater.game_updates.offers.size() == 1 && !fs::exists(nest / "games/wrong-game"),
        "mismatched manifest leaves game retryable and holds the rebooting service");
    release("3.0", "test-game");
    HandleButton(Button::A, screen, updater, db, args);
    Expect(!updater.update_action_pending, "system install waits for game updates");
    finish_games();
    Expect(updater.nest->Installed().at("test-game").installed_version == "3.0" &&
        updater.update_action_pending && updater.update_action_install,
        "combined update hands off to system service after game commit");
  }
  {
    // The menu, Continue lookup and helper must agree on the automatic profile.
    const auto cores = dir / ".config/retroarch/cores";
    fs::create_directories(cores);
    const auto stock = cores / "mupen64plus_libretro.so";
    const auto fast = cores / gb::core::kN64FastCore;
    const auto spi = cores / gb::core::kN64SpiLibrary;
    for (const auto& file : {stock, fast, spi}) std::ofstream(file) << "fixture";
    setenv("HOME", dir.c_str(), 1);
    for (const auto* variable : {"GAMEBIRD_N64_FAST_ROM", "GAMEBIRD_N64_FAST_CORE", "GAMEBIRD_N64_SPI"})
      unsetenv(variable);
    const auto rom = dir / "fixture.z64";
    std::string header(64, '\0');
    header.replace(0, 4, "\x80\x37\x12\x40");
    header.replace(16, 8, "\xfd\xa2\x45\xd2\xa7\x4a\x3d\x47");
    header[62] = 'E';
    std::ofstream(rom, std::ios::binary) << header;
    Expect(db.UpsertSystem({"n64", "N64", ".z64", "retroarch",
                             "/bin/true -L " + stock.string() + " {rom_path}"}) &&
           db.UpsertGame({.system_id="n64", .library_root=dir.string(), .path=rom.string(),
                          .filename="fixture.z64", .title="Test", .sort_title="test", .size_bytes=64}),
           "N64 profile fixture added");
    std::vector<gb::db::GameSummary> games;
    if (db.ListGamesBySystem("n64", false, games) && games.size() == 1) {
      const int id = games.front().id;
      Expect(gb::core::ResolveEffectiveLaunch(db, id, effective, error) &&
             gb::core::SelectN64FastMode(args.db_path, effective), "resolve default Fast Mode");
      const auto directory = gb::core::ContinueDirectory(args.db_path, effective);
      fs::create_directories(directory);
      std::ofstream(directory / "current.auto") << "fast save";
      OpenGameMenu(db, ui, lib, args, id);
      Expect(lib.can_resume && OpenLaunchOptionsForGame(db, ui, lib) &&
             lib.launch_options_effective_core == "N64 Fast Mode" &&
             lib.launch_options_effective_warning.empty(), "Fast Mode displayed and resumable by default");
      SavePreview(previews, "n64-auto-fast", ui, lib);
      const auto& choices = lib.launch_options_core_paths;
      Expect(choices.size() >= 3 && choices[1] == stock && choices[2] == fast &&
             std::find(choices.begin(), choices.end(), spi.string()) == choices.end() &&
             std::count(choices.begin(), choices.end(), fast.string()) == 1,
             "only one N64 profile is offered and no raw SPI library");
      lib.launch_options_core_selected = 1;
      Expect(SaveLaunchOptions(db, lib) && lib.launch_options_effective_core == stock.filename(),
             "stock core can be pinned");
      RefreshGameMenu(db, lib, args);
      Expect(!lib.can_resume, "stock core cannot load Fast Mode saves");
      // Switch to an unrecognized cartridge and use the actual menu controls.
      header[16] = 0;
      std::ofstream(rom, std::ios::binary) << header;
      auto press = [&](Button b) { HandleButton(b, ui, lib, db, args); };
      lib.launch_options_selected = 1;
      press(Button::Right);
      Expect(LaunchCoreChoiceLabel(lib) == "N64 Fast Mode", "Fast Mode choice has a short label");
      press(Button::Down); press(Button::Down); press(Button::Down); press(Button::A);
      Expect(lib.launch_options_effective_core == "N64 Fast Mode" &&
             lib.launch_options_effective_source == "SPI" &&
             lib.launch_options_effective_warning.empty(), "fast applies to an unlisted game");
      SavePreview(previews, "n64-game-fast", ui, lib);
      press(Button::Down); press(Button::A);
      Expect(lib.launch_options_effective_core == stock.filename(), "clear restores automatic selection");
      lib.systems = {{.id="n64", .name="Nintendo 64"}};
      lib.system_selected = 0;
      Expect(OpenLaunchOptionsForSystem(db, ui, lib) && LaunchCoreChoiceLabel(lib) == "AUTO",
             "system defaults to automatic");
      press(Button::Down); press(Button::Right); press(Button::Right);
      press(Button::Down); press(Button::Down); press(Button::Down); press(Button::A);
      Expect(lib.launch_options_effective_core == "N64 Fast Mode", "system request displayed");
      SavePreview(previews, "n64-system-fast", ui, lib);
      OpenGameMenu(db, ui, lib, args, id);
      Expect(OpenLaunchOptionsForGame(db, ui, lib) &&
             LaunchCoreChoiceLabel(lib) == "INHERIT (FAST)" &&
             lib.launch_options_effective_core == "N64 Fast Mode", "game inherits system Fast Mode");
      press(Button::Down); press(Button::Right);
      Expect(LaunchCoreChoiceLabel(lib) == "Standard", "game can opt out of system Fast Mode");
      press(Button::Down); press(Button::Down); press(Button::Down); press(Button::A);
      Expect(lib.launch_options_effective_core == stock.filename(), "game stock wins over Fast Mode");
      press(Button::Down); press(Button::A);
      Expect(lib.launch_options_effective_core == "N64 Fast Mode", "clear restores system Fast Mode");
      fs::remove(fast);
      Expect(OpenLaunchOptionsForSystem(db, ui, lib) &&
             LaunchCoreChoiceLabel(lib) == "N64 Fast Mode" &&
             lib.launch_options_effective_core == "N64 Fast Mode",
             "SPI-only install shows the saved system profile");
      OpenGameMenu(db, ui, lib, args, id);
      Expect(OpenLaunchOptionsForGame(db, ui, lib) && lib.launch_options_effective_source == "SPI",
             "SPI-only install resolves the inherited game profile");
      fs::remove(spi);
      Expect(RefreshEffectiveLaunch(db, lib) && lib.launch_options_effective_core == stock.filename() &&
             !lib.launch_options_effective_warning.empty(), "missing profile falls back to stock");

    } else {
      Expect(false, "N64 profile fixture visible");
    }
  }
  db.Close(); fs::remove_all(dir);
  return failures ? 1 : 0;
}
