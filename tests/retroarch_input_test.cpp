#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "core/retroarch_input.h"

namespace {

int failures = 0;

void Expect(const bool condition, const std::string& message) {
  if (!condition) {
    ++failures;
    std::cerr << "FAIL: " << message << '\n';
  }
}

bool Contains(const std::string& text, const std::string& expected) {
  return text.find(expected) != std::string::npos;
}

}  // namespace

int main() {
  const std::vector<std::pair<std::string, std::string>> bindings = {
      {"up", "btn:h0up"},
      {"down", "axis:+1"},
      {"a", "btn:1"},
      {"b", "key:d"},
      {"left", "axis:-0"},
      {"start", "btn:7"},
      {"select", "btn:6"},
      {"ignored", "unknown:4"},
  };
  const std::string config =
      gb::core::BuildRetroArchInputConfig("Test Pad", bindings, 2);
  std::istringstream lines(config);
  std::set<std::string> keys;
  for (std::string line; std::getline(lines, line);) {
    if (!line.starts_with("input_")) continue;
    const auto key = line.substr(0, line.find(' '));
    Expect(keys.insert(key).second, "emit only one value for " + key);
  }
  Expect(Contains(config, "# Active device: Test Pad"), "write device comment");
  Expect(Contains(config, "input_player1_joypad_index = \"2\""),
         "select active joypad index");
  Expect(Contains(config, "input_player2_joypad_index = \"0\""),
         "fill remaining slots without duplicating the active pad");
  Expect(Contains(config, "input_player1_up_btn = \"h0up\""),
         "write hat binding");
  Expect(Contains(config, "input_enable_hotkey_btn = \"6\""),
         "keep Select as RetroArch's hotkey modifier");
  Expect(Contains(config, "input_exit_emulator_btn = \"7\""),
         "keep Start as the exit action");
  Expect(!Contains(config, "input_volume_up_btn"),
         "leave volume to the independent GameBird HUD monitor");
  Expect(Contains(config, "input_player1_a_btn = \"1\""),
         "write button binding");
  Expect(Contains(config, "input_player1_b = \"d\""),
         "write keyboard binding");
  Expect(Contains(config, "input_player1_left_axis = \"-0\""),
         "write axis binding");
  Expect(!Contains(config, "input_player1_ignored"), "ignore invalid encoding");
  Expect(Contains(config, "input_player1_a = \"nul\""),
         "clear inherited keyboard binding");
  Expect(Contains(config, "input_player1_b_btn = \"nul\""),
         "clear inherited joypad binding");

  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto dir = std::filesystem::temp_directory_path() /
                   ("gamebird-ra-input-test-" + std::to_string(stamp));
  const auto path = dir / "retroarch-input.cfg";
  std::string error;
  Expect(gb::core::WriteRetroArchInputConfig(path.string(), "Test Pad", bindings,
                                              2, error),
         "atomically write config: " + error);
  std::ifstream in(path);
  std::ostringstream saved;
  saved << in.rdbuf();
  Expect(saved.str() == config, "saved config matches generated config");

  const std::string live_config = gb::core::BuildRetroArchInputConfig(
      "Second Pad", bindings, std::vector<int>{3, 1, 3, -1});
  Expect(Contains(live_config, "input_player1_joypad_index = \"3\""),
         "put preferred live pad in player one");
  Expect(Contains(live_config, "input_player2_joypad_index = \"1\""),
         "put second live pad in player two");
  Expect(Contains(live_config, "input_player3_joypad_index = \"0\""),
         "fill with first unused pad index");
  Expect(!Contains(live_config, "input_player3_joypad_index = \"3\""),
         "remove duplicate live pad indices");

  // RetroArch keeps the first occurrence in an appended file. A USB pad can
  // have different Start and Select indices from the Game Bird's buttons.
  const std::string tv_defaults =
      "input_driver = \"udev\"\ninput_joypad_driver = \"udev\"\n"
      "audio_device = \"hdmi:CARD=vc4hdmi,DEV=0\"\n"
      "input_device_p1 = \"0\"\n"
      "  input_player1_joypad_index\t= \"0\"\n"
      "# input_exit_emulator_btn = example\n"
      "input_enable_hotkey_btn = \"6\"\n"
      "input_exit_emulator_btn=\"7\"";
  auto tv_config = [&](const std::string& generated) {
    std::istringstream defaults(tv_defaults);
    const auto merged = gb::core::MergeRetroArchTvInputConfig(defaults, generated);
    std::istringstream fields(merged);
    std::set<std::string> seen;
    for (std::string line; std::getline(fields, line);) {
      const auto first = line.find_first_not_of(" \t");
      if (first == std::string::npos || line[first] == '#') continue;
      const auto key = line.substr(first, line.find_first_of(" \t=", first) - first);
      Expect(seen.insert(key).second, "one effective TV setting for " + key);
    }
    Expect(Contains(merged, "input_driver = \"udev\"\ninput_joypad_driver = \"udev\"") &&
               Contains(merged, "audio_device = \"hdmi:CARD=vc4hdmi,DEV=0\"") &&
               Contains(merged, "input_device_p1 = \"0\"") &&
               Contains(merged, "# input_exit_emulator_btn = example"),
           "keep TV drivers, HDMI audio, unrelated fields and comments");
    return merged;
  };
  const auto usb = tv_config(gb::core::BuildRetroArchInputConfig(
      "USB SNES", {{"left", "axis:-0"}, {"right", "axis:+0"}, {"up", "axis:-1"},
                   {"down", "axis:+1"}, {"select", "btn:8"}, {"start", "btn:9"}}, 0));
  Expect(Contains(usb, "input_player1_joypad_index = \"0\"") &&
             Contains(usb, "input_player1_left_axis = \"-0\"") &&
             Contains(usb, "input_player1_up_axis = \"-1\"") &&
             Contains(usb, "input_enable_hotkey_btn = \"8\"") &&
             Contains(usb, "input_exit_emulator_btn = \"9\""),
         "use SNES axis bindings and the remapped exit chord on the first udev pad");
  const auto partial = tv_config(gb::core::BuildRetroArchInputConfig(
      "Second pad", {{"start", "btn:10"}}, 1));
  Expect(Contains(partial, "input_player1_joypad_index = \"1\"") &&
             Contains(partial, "input_enable_hotkey_btn = \"6\"") &&
             Contains(partial, "input_exit_emulator_btn = \"10\""),
         "a partial mapping retains only the missing TV fallback");
  const auto fallback = tv_config(gb::core::BuildRetroArchInputConfig("", {}));
  Expect(Contains(fallback, "input_player1_joypad_index = \"0\"") &&
             Contains(fallback, "input_enable_hotkey_btn = \"6\"") &&
             Contains(fallback, "input_exit_emulator_btn=\"7\"\n"),
         "an unconfigured pad keeps both TV hotkeys");
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);

  if (failures == 0) {
    std::cout << "retroarch_input_test: PASS\n";
  }
  return failures == 0 ? 0 : 1;
}
