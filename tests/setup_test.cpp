#include "ui/screens/setup.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <unistd.h>

namespace {
using gb::platform::Button;
using Setup = gb::ui::screens::SetupController;
using Action = Setup::Action;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

void Expect(bool condition, const char* why) {
  if (!condition) throw std::runtime_error(why);
}
void Wait(Setup& setup) {
  for (int i = 0; i < 500 && !setup.Tick(); ++i) std::this_thread::sleep_for(2ms);
  Expect(!setup.Busy(), "save completes");
}

void Run(const fs::path& data, const fs::path& preview) {
  const auto marker = data / "setup-v1";
  const auto saved = [&] { std::string text; std::ifstream(marker) >> text; return text; };
  Setup skip;
  Expect(skip.Open(data), "new profile opens");
  Expect(skip.HandleButton(Button::B) == Action::Finish && !skip.Active(), "skip on welcome");
  Expect(saved() == "skipped" && !skip.Open(data), "skip persists");
  Expect(skip.Open(data, true) && skip.Replaying(), "can replay from settings");
  skip.HandleButton(Button::A);
  Expect(skip.HandleButton(Button::Start) == Action::Finish && saved() == "skipped",
         "replaying never overwrites original completion");
  std::ofstream(marker) << "bad-value";
  Setup interrupted;
  Expect(interrupted.Open(data), "invalid marker starts at welcome");
  interrupted.HandleButton(Button::A);
  Expect(saved() == "wifi", "first step recorded");
  Setup resume;
  Expect(resume.Open(data) && resume.HandleButton(Button::A) == Action::Wifi, "resume at Wi-Fi");
  resume.ReturnFromWifi(true);
  resume.HandleButton(Button::A);
  Expect(saved() == "time", "connected Wi-Fi offers continue first");
  resume.HandleButton(Button::B);
  Expect(saved() == "wifi", "back is checkpointed");
  resume.HandleButton(Button::Start);
  Expect(saved() == "skipped", "start skips on intermediate pages");

  fs::remove(marker);
  const auto ui = std::this_thread::get_id();
  std::vector<std::string> changes;
  bool succeed = false;
  Setup setup([&](std::string key, std::string value) {
    Expect(std::this_thread::get_id() != ui, "system writes run in a worker");
    changes.push_back(key + "=" + value);
    return succeed;
  });
  const auto show = [&](const char* name) {
    gb::render::Surface240 surface;
    setup.Draw(surface, gb::render::DefaultTheme());
    if (preview.empty()) return;
    fs::create_directories(preview);
    std::ofstream out(preview / (std::string(name) + ".ppm"), std::ios::binary);
    out << "P6\n240 240\n255\n";
    for (int i = 0; i < 240 * 240; ++i) {
      const auto p = surface.Pixels()[i];
      out.put(static_cast<char>((p >> 11) * 255 / 31));
      out.put(static_cast<char>(((p >> 5) & 63) * 255 / 63));
      out.put(static_cast<char>((p & 31) * 255 / 31));
    }
  };
  auto key = [&](Button b) { return setup.HandleButton(b); };
  Expect(setup.Open(data), "clean profile");
  show("01-welcome");
  key(Button::A);
  show("02-wifi");
  key(Button::Down);
  key(Button::A);
  Expect(saved() == "time" && changes.empty(), "Wi-Fi optional");
  show("03-time");
  key(Button::A);
  show("04-regions");
  for (int i = 0; i < 16; ++i) key(Button::Left);
  key(Button::A);
  show("05-cities");
  key(Button::Right);
  Expect(setup.Position().index >= 6, "jump by page");
  key(Button::B);
  key(Button::Up);
  key(Button::A);  // UTC is the last region.
  key(Button::Start);
  Expect(setup.Active() && setup.Busy(), "ignores inputs until a save is acknowledged");
  Wait(setup);
  Expect(saved() == "time" && !setup.Error().empty(), "failed save leaves a retry path");
  succeed = true;
  key(Button::A);
  Wait(setup);
  Expect(saved() == "name" && changes.size() == 2 && changes.back() == "timezone=UTC", "UTC saved");
  show("06-name");
  key(Button::A);
  key(Button::X);
  Expect(!setup.Error().empty() && !setup.Busy(), "empty name rejected");
  key(Button::A);
  key(Button::Right);
  key(Button::A);
  key(Button::Y);
  key(Button::Right);
  key(Button::A);
  show("07-keyboard");
  key(Button::X);
  Wait(setup);
  Expect(saved() == "family" && changes.back() == "hostname=ac", "keyboard submits edited name");
  show("08-family");
  Expect(key(Button::A) == Action::Family, "launches family controls");
  setup.ReturnFromFamily(true);
  key(Button::A);
  show("09-finish");
  Expect(saved() == "finish", "confirmation page");
  key(Button::Down);
  Expect(key(Button::A) == Action::OpenNest && saved() == "done", "finish and open Nest");
  Expect(!setup.Open(data), "no repeated setup after completing");
  Expect(setup.Open(data, true), "manual restart after completing");
  key(Button::B);
  Expect(saved() == "done", "manual cancel preserves completion");

  Setup offline;
  Expect(offline.Open(data, true), "offline replay");
  offline.HandleButton(Button::A);
  for (int i = 0; i < 4; ++i) {
    offline.HandleButton(Button::Down);
    offline.HandleButton(Button::A);
  }
  Expect(offline.HandleButton(Button::A) == Action::Finish, "each optional step can be skipped");
  Setup blocked;
  Expect(blocked.Open(marker) && blocked.HandleButton(Button::B) == Action::Finish &&
         !blocked.Error().empty(), "write failure is visible and cannot trap the player");
}
}  // namespace

int main(int argc, char** argv) {
  const auto data = fs::temp_directory_path() / ("gamebird-setup-" + std::to_string(getpid()));
  try {
    Run(data, argc > 1 ? argv[1] : "");
    fs::remove_all(data);
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    fs::remove_all(data);
    return 1;
  }
}
