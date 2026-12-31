#include "ui/idle.h"
#include "core/settings.h"
#include <cstdlib>
#include <iostream>
#include <unistd.h>
#include <zlib.h>

#define CHECK(expr) do { if (!(expr)) { std::cerr << "Failed at " << __LINE__ << ": " #expr "\n"; return 1; } } while (0)
int main() {
  using namespace gb::ui;
  using Mode = IdleDisplay::Mode;
  using namespace gb::platform;
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / ("idle-test-" + std::to_string(getpid()));
  fs::create_directories(dir);
  const auto file = dir / "settings.json";
  gb::core::RuntimeSettings settings;
  std::string error;
  CHECK(gb::core::LoadRuntimeSettings(file, settings, error) && settings.screensaver_minutes == 3);
  for (int minutes : {0,1,3,5,10}) {
    settings.screensaver_minutes = minutes;
    settings.menu_animations = false;
    CHECK(gb::core::SaveRuntimeSettings(file, settings, error));
    CHECK(gb::core::LoadRuntimeSettings(file, settings, error));
    CHECK(settings.screensaver_minutes == minutes && !settings.menu_animations);
    IdleDisplay idle(0);
    InputFrame frame;
    unsigned start = minutes ? minutes * 60000 : 600000;
    CHECK(idle.Update(start - 1, true, minutes, frame) == Mode::Menu);
    CHECK(idle.Update(start, true, minutes, frame) == (minutes ? Mode::Saver : Mode::Sleep));
    CHECK(idle.Update(minutes == 10 ? 660000 : 600000, true, minutes, frame) == Mode::Sleep);
  }
  std::ofstream(file) << "{\"screensaver_minutes\": 15}";
  CHECK(gb::core::LoadRuntimeSettings(file, settings, error) && settings.screensaver_minutes == 3);
  for (auto screen : {Screen::Setup,Screen::Wifi,Screen::InputSetup,Screen::InputTest,
      Screen::Bluetooth,Screen::NetworkAccess,Screen::Update,Screen::ScrapeProgress})
    CHECK(!IdleScreen(screen));
  CHECK(IdleScreen(Screen::Home) && IdleScreen(Screen::Nest) && IdleScreen(Screen::GameList));
  for (auto button : {Button::A,Button::B,Button::Start,Button::Down,Button::Select,Button::X}) {
    IdleDisplay idle(0);
    InputFrame frame;
    CHECK(idle.Update(600000, false, 3, frame) == Mode::Menu);
    CHECK(idle.Update(779999, true, 3, frame) == Mode::Menu);
    CHECK(idle.Update(780000, true, 3, frame) == Mode::Saver);
    InputEvent ev;
    ev.button = button; ev.raw_type = 1; ev.raw_code = 304; ev.device_path = "pad1";
    unsigned now = 780001;
    for (int value : {1,2,2,2,0,1}) {
      frame.devices_changed = value == 2;
      ev.raw_value = value;
      frame.events = {ev}; frame.pressed = {button};
      CHECK(idle.Update(now++, true, 3, frame) == Mode::Menu);
      CHECK(frame.events.empty() == (now != 780007));
      if (frame.events.empty()) CHECK(frame.pressed.empty());
    }
  }

  // Two uniform synthetic color buffers exercise decoding, elapsed-time seek,
  // wrap, truncation, no-op polls and repeated open/close without shipping art.
  std::vector<unsigned char> a(115200, 1), b(115200, 2);
  auto pack = [](auto& v) {
    std::vector<unsigned char> buffer(120000);
    uLongf size = buffer.size();
    if (compress(buffer.data(), &size, v.data(), v.size()) != Z_OK) std::abort();
    buffer.resize(size);
    return buffer;
  };
  a = pack(a); b = pack(b);
  {
    std::ofstream out(dir/"two", std::ios::binary);
    const std::uint32_t ix[] = {2,20,20u + unsigned(a.size()),20u + unsigned(a.size() + b.size())};
    out.write("GBV2", 4).write(reinterpret_cast<const char*>(ix), sizeof(ix));
    for (const auto* f : {&a,&b}) out.write(reinterpret_cast<const char*>(f->data()), f->size());
  }
  IdleMovie movie;
  gb::render::Surface240 surface;
  CHECK(!movie.Open(file, 0));
  for (int i = 0; i < 25; ++i) {
    CHECK(movie.Open(dir/"two", 10));
    CHECK(movie.Render(10,surface) && surface.Pixels()[0] == 257);
    CHECK(!movie.Render(1000,surface));
    CHECK(movie.Render(35810,surface) && surface.Pixels()[57599] == 514);
    CHECK(movie.Render(36010,surface) && surface.Pixels()[0] == 257);
    movie.Close();
  }
  fs::resize_file(dir/"two", 28);
  CHECK(!movie.Open(dir/"two", 0));
  fs::remove_all(dir);
}
