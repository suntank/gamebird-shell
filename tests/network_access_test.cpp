#include "ui/screens/network_access.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace gb::ui::screens {
namespace {
using namespace std::chrono_literals;
using platform::Button;
using Controller = NetworkAccessController;

void Check(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

void Wait(Controller& controller) {
  const auto deadline = std::chrono::steady_clock::now() + 3s;
  while (controller.Busy() && std::chrono::steady_clock::now() < deadline) {
    if (controller.Tick()) break;
    std::this_thread::sleep_for(1ms);
  }
  Check(!controller.Busy(), "access worker completes");
}

std::array<std::string, 2> states{"disabled", "disabled"};
std::array<std::string, 2> passwords;
bool fail = false;
int changes = 0;
std::thread::id ui_thread;
std::promise<void> release;
auto ready = release.get_future().share();

platform::ProcessCaptureResult Mock(const std::vector<std::string>& args,
                                    std::string_view input) {
  Check(std::this_thread::get_id() != ui_thread, "helper is off the UI thread");
  Check(ready.wait_for(2s) == std::future_status::ready, "open does not wait on helper");
  Check(args.size() == 9 && args[0] == "/usr/bin/timeout" && args[4] == "/usr/bin/sudo" &&
        args[5] == "-n" && args[6] == "/usr/local/lib/gamebird/gamebird-access",
        "bounded, non-interactive helper invocation");
  const int i = args[7] == "ssh" ? 1 : 0;
  Check(i || args[7] == "samba", "only supported services");
  platform::ProcessCaptureResult result;
  result.process.exit_code = 0;
  if (args[8] == "status") {
    Check(input.empty(), "no password on status");
    result.output = states[i] + "\n";
    if (states[i] == "unavailable") result.process.exit_code = 1;
    return result;
  }
  ++changes;
  if (args[8] == "enable") {
    Check(input.size() == 17 && input.back() == '\n', "password sent via stdin");
    input.remove_suffix(1);
    Check(input.find_first_not_of("ABCDEFGHJKLMNPQRSTUVWXYZ23456789") == input.npos,
          "readable password alphabet");
    for (const auto& arg : args) Check(arg.find(input) == arg.npos, "no password in argv");
    if (!fail) {
      passwords[i] = input;
      states[i] = "enabled";
    }
  } else {
    Check(args[8] == "disable" && input.empty(), "disable without credentials");
    if (!fail) states[i] = "disabled";
  }
  if (fail) {
    result.output = "private helper output";
    result.process.exit_code = 1;
  }
  return result;
}

void Preview(const std::filesystem::path& directory, const char* name, const Controller& c) {
  render::Surface240 surface;
  c.Draw(surface, render::DefaultTheme());
  if (directory.empty()) return;
  std::filesystem::create_directories(directory);
  std::ofstream out(directory / (std::string(name) + ".ppm"), std::ios::binary);
  out << "P6\n240 240\n255\n";
  for (int i = 0; i < 240 * 240; ++i) {
    const auto p = surface.Pixels()[i];
    out.put(static_cast<char>((p >> 11) * 255 / 31));
    out.put(static_cast<char>(((p >> 5) & 63) * 255 / 63));
    out.put(static_cast<char>((p & 31) * 255 / 31));
  }
}
}  // namespace

struct NetworkAccessTest {
  static void Run(const std::filesystem::path& directory) {
    using Status = Controller::Status;
    using View = Controller::View;
    Controller c;
    c.runner_ = Mock;
    ui_thread = std::this_thread::get_id();
    c.Open();
    Check(c.Busy() && !c.Tick(), "poll returns immediately");
    Check(c.HandleButton(Button::B), "can leave while loading status");
    c.Open();
    release.set_value();
    Wait(c);
    Check(c.data_.status[0] == Status::Off && c.data_.status[1] == Status::Off,
          "opening does not enable either service");
    Preview(directory, "overview", c);

    const auto press = [&](Button button) { Check(!c.HandleButton(button), "stay in access UI"); };
    press(Button::Y);
    Check(c.view_ == View::Overview, "cannot rotate disabled service");
    press(Button::A);
    press(Button::A);
    Check(c.view_ == View::Confirm && !c.Busy(), "double A cannot enable access");
    Preview(directory, "samba-confirm", c);
    press(Button::B);
    Check(changes == 0, "cancel changes nothing");
    press(Button::A);
    press(Button::X);
    press(Button::B);
    Wait(c);
    const auto& data = c.data_;
    Check(data.status[0] == Status::On && data.status[1] == Status::Off &&
          c.view_ == View::Password && data.password &&
          passwords[0] == std::string_view(data.password->line.data(), 16),
          "Samba only and exact new password");
    c.data_.ip = "192.168.100.200";
    Preview(directory, "samba-login", c);
    press(Button::B);
    Check(!data.password && c.view_ == View::Overview, "dismiss erases password");
    Preview(directory, "samba-on", c);
    const std::string previous = passwords[0];
    press(Button::Y);
    Preview(directory, "samba-replace", c);
    press(Button::X);
    Wait(c);
    Check(previous != passwords[0] && data.password, "rotation issues fresh password");
    c.hide_at_ = {};
    Check(c.Tick() && !data.password, "password expires even without input");
    press(Button::Down);
    Check(c.Position().index == 1, "can select SSH");
    press(Button::A);
    Preview(directory, "ssh-confirm", c);
    press(Button::X);
    Wait(c);
    Check(data.status[1] == Status::On && data.status[0] == Status::On &&
          passwords[0] != passwords[1], "SSH uses an independent password");
    c.data_.ip = "192.168.100.200";
    Preview(directory, "ssh-login", c);
    press(Button::B);
    Preview(directory, "ssh-on", c);
    press(Button::A);
    Preview(directory, "ssh-off-confirm", c);
    press(Button::X);
    Wait(c);
    Check(data.status[1] == Status::Off && data.status[0] == Status::On && !data.password,
          "disable affects only selected service");
    fail = true;
    press(Button::A);
    press(Button::X);
    Wait(c);
    Check(!data.error.empty() && data.error.find("private") == std::string::npos &&
          !data.password && data.status[1] == Status::Off, "failed enable displays no secret");
    fail = false;
    states[1] = "failed";
    press(Button::X);
    Wait(c);
    Check(data.status[1] == Status::Failed, "failed but enabled differs from off");
    Preview(directory, "failed", c);
    press(Button::Y);
    Check(c.view_ == View::Confirm, "can reprovision failed service");
    press(Button::B);
    press(Button::A);
    press(Button::X);
    Wait(c);
    Check(data.status[1] == Status::Off, "can disable failed service");
    states = {"enabled-extra", "unavailable"};
    press(Button::X);
    Wait(c);
    press(Button::A);
    Check(data.status[0] == Status::Unknown && data.status[1] == Status::Unknown &&
          c.view_ == View::Overview && changes == 6, "bad or missing service status fails closed");
    Preview(directory, "unavailable", c);
    Check(c.HandleButton(Button::B), "leave for Tools");
  }
};
}  // namespace gb::ui::screens

int main(int argc, char** argv) {
  try {
    gb::ui::screens::NetworkAccessTest::Run(argc > 1 ? argv[1] : "");
    return 0;
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
