#include "ui/screens/network_access.h"

#include <linux/input-event-codes.h>
#include <algorithm>
#include <string.h>
#include <unistd.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

#include "ui/screens/access_words.h"
#include "ui/screens/home.h"
#include "ui/widgets/text.h"

namespace gb::ui::screens {
namespace {
using namespace std::chrono_literals;
using platform::Button;
using Controller = NetworkAccessController;

void Check(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

void Wait(Controller& controller, std::chrono::seconds timeout = 3s) {
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (controller.Busy() && std::chrono::steady_clock::now() < deadline) {
    if (controller.Tick()) break;
    std::this_thread::sleep_for(1ms);
  }
  Check(!controller.Busy(), "access worker completes");
}

std::array<std::string, 2> states{"disabled", "disabled"};
std::array<std::string, 2> passwords;
bool fail = false;
bool fail_login = false;
int logins = 0;
int changes = 0;
std::thread::id ui_thread;
std::promise<void> release;
auto ready = release.get_future().share();

platform::ProcessCaptureResult Mock(const std::vector<std::string>& args,
                                    std::string_view input) {
  Check(std::this_thread::get_id() != ui_thread, "helper is off the UI thread");
  Check(ready.wait_for(2s) == std::future_status::ready, "open does not wait on helper");
  if (args.size() == 10 && args[4] == "/usr/bin/smbclient") {
    Check(args == std::vector<std::string>{"/usr/bin/timeout", "-k", "2s", "10s",
          "/usr/bin/smbclient", "//127.0.0.1/GameBird", "-A", "/dev/stdin", "-c", "pwd"},
          "bounded local check as shell user");
    Check(input == "username = gamebird\npassword = " + passwords[0] + "\n",
          "check the exact provisioned credentials");
    platform::ProcessCaptureResult result;
    result.process.exit_code = fail_login ? 1 : 0;
    result.output = "private client output";
    ++logins;
    return result;
  }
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
    Check(input.size() >= 11 && input.size() <= 65 && input.back() == '\n',
          "password sent via stdin");
    input.remove_suffix(1);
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

// Split the actual stdin value independently of the UI, and compare every
// pixel inside the password box, including capitalisation and the last symbol.
void CheckGenerated(const Controller& c, std::string_view password) {
  auto tail = password;
  std::size_t split = 0;
  for (int group = 0; group < 4; ++group) {
    const auto length = tail.find_first_of("0123456789");
    Check(length >= 3 && length <= 5 && length + 3 <= tail.size(), "complete word and suffix");
    Check(std::binary_search(kAccessWords.begin(), kAccessWords.end(), tail.substr(0, length)),
          "words come from the vetted list");
    Check(tail[length + 1] >= '0' && tail[length + 1] <= '9' &&
          std::string_view("-+@#!$%?=&").find(tail[length + 2]) != tail.npos,
          "each word has two digits and a symbol");
    tail.remove_prefix(length + 3);
    if (group == 1) split = password.size() - tail.size();
  }
  Check(tail.empty() && split <= 16 && password.size() - split <= 16, "two complete lines");
  const auto theme = render::DefaultTheme();
  render::Surface240 screen, reference;
  c.Draw(screen, theme);
  reference.Clear(theme.bg);
  widgets::DrawText(reference, 24, 81, password.substr(0, split), theme.gold, 2, true);
  widgets::DrawText(reference, 24, 100, password.substr(split), theme.gold, 2, true);
  for (int y = 76; y < 119; ++y)
    for (int x = 17; x < 223; ++x)
      Check(screen.Pixels()[y * 240 + x] == reference.Pixels()[y * 240 + x],
            "login frame contains the exact full password");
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
#ifdef GBSHELL_TEST_SAMBA_VM
  // Compiled only for the disposable guest. Never print, export or capture
  // password screens, helper output, client output or generated credentials.
  static void RoundTrip(std::string_view password) {
    char path[] = "/tmp/gamebird-share-XXXXXX";
    Check(mkdtemp(path) != nullptr, "VM transfer directory failed");
    const std::filesystem::path root = path;
    const std::string remote = root.filename().string() + ".txt";
    const auto sample = root / "sample", copy = root / "copy";
    const std::string contents = "Game Bird network menu test";
    std::ofstream(sample) << contents;
    constexpr std::string_view prefix = "username = gamebird\npassword = ";
    std::array<char, prefix.size() + 65> login{};
    std::copy(prefix.begin(), prefix.end(), login.begin());
    std::copy(password.begin(), password.end(), login.begin() + prefix.size());
    login[prefix.size() + password.size()] = '\n';
    const auto result = platform::RunProcessCapture(
        {"/usr/bin/timeout", "-k", "2s", "35s", "/usr/bin/smbclient", "//10.0.0.240/GameBird",
         "-A", "/dev/stdin", "-c", "put " + sample.string() + " " + remote + "; get " +
         remote + " " + copy.string() + "; del " + remote},
        {login.data(), prefix.size() + password.size() + 1});
    explicit_bzero(login.data(), login.size());
    std::string received;
    std::getline(std::ifstream(copy), received);
    std::filesystem::remove_all(root);
    Check(result.process.exit_code == 0 && received == contents &&
          !std::filesystem::exists(std::filesystem::path("/data/gamebird-shell/roms") / remote),
          "Independent private-address share copy, read or delete failed");
  }

  static void Vm() {
    std::string cmdline;
    std::getline(std::ifstream("/proc/cmdline"), cmdline);
    cmdline = " " + cmdline + " ";
    Check(geteuid() != 0 && cmdline.find(" gamebird.smoke=1 ") != cmdline.npos &&
          cmdline.find(" gamebird.switches=1 ") != cmdline.npos &&
          std::filesystem::is_regular_file("/etc/gamebird/vm-check.py"),
          "Only run as the owner on the disposable smoke guest");
    for (const auto& device : std::filesystem::directory_iterator("/sys/class/net"))
      Check(device.path().filename() == "lo", "Service test requires an isolated VM");
    using Status = Controller::Status;
    Controller c;  // Keep the production runner, sudo rules, helper and Samba client.
    const auto press = [&](Button key) { Check(!c.HandleButton(key), "unexpected menu exit"); };
    c.Open();
    Wait(c, 90s);
    Check(c.data_.status[0] == Status::Off && c.data_.status[1] == Status::Off,
          "Expected both services off before the VM UI test");
    for (const auto entry : {Button::A, Button::Y}) {
      press(entry);
      press(Button::X);
      Wait(c, 90s);
      Check(c.data_.status[0] == Status::On && c.data_.status[1] == Status::Off &&
            c.data_.password && c.data_.login_checked, "UI generated login failed");
      CheckGenerated(c, c.data_.password->Text());
      RoundTrip(c.data_.password->Text());
      press(Button::B);
      Check(!c.data_.password, "UI failed to clear password");
    }
    press(Button::Y);
    press(Button::Y);
    Check(c.view_ == Controller::View::Editor, "UI password keyboard failed");
    // Use a fresh random entry on each run. No test credential is embedded.
    std::array<unsigned char, 20> choices{};
    Check(getentropy(choices.data(), choices.size()) == 0, "VM entropy unavailable");
    Controller::Password manual;
    for (auto& choice : choices) {
      const int target = choice % 36;
      for (int i = 0, n = (target / 6 - c.key_ / 6 + 6) % 6; i < n; ++i) press(Button::Down);
      for (int i = 0, n = (target % 6 - c.key_ % 6 + 6) % 6; i < n; ++i) press(Button::Right);
      press(Button::A);
      manual.line[manual.size++] = kWifiKeyboardPages[0][target];
      choice = 0;
    }
    Check(c.typed_->Text() == manual.Text(), "VM keyboard entry mismatch");
    press(Button::X);
    Wait(c, 90s);
    Check(c.data_.login_checked && !c.typed_ && !c.data_.password, "UI manual login failed");
    RoundTrip(manual.Text());
    press(Button::A);
    press(Button::X);
    Wait(c, 90s);
    Check(c.data_.status[0] == Status::Off && c.data_.status[1] == Status::Off,
          "UI did not disable the share");
  }
#endif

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
          passwords[0] == data.password->Text() && data.login_checked && logins == 1,
          "Samba only and exact new password");
    CheckGenerated(c, passwords[0]);
    c.hide_at_ = {};
    press(Button::X);
    Check(c.hide_at_ > std::chrono::steady_clock::now() + 4min && !c.Tick(),
          "owner can extend display without regenerating");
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
    CheckGenerated(c, passwords[0]);
    c.hide_at_ = {};
    Check(c.Tick() && !data.password, "password expires even without input");
    press(Button::Down);
    Check(c.Position().index == 1, "can select SSH");
    press(Button::A);
    Preview(directory, "ssh-confirm", c);
    press(Button::X);
    Wait(c);
    Check(data.status[1] == Status::On && data.status[0] == Status::On &&
          passwords[0] != passwords[1] && logins == 2, "SSH uses an independent password");
    CheckGenerated(c, passwords[1]);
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
    const int previous_changes = changes;
    const auto key = [&](unsigned code, int value = 1) {
      platform::InputEvent ev;
      ev.is_keyboard = true;
      ev.raw_type = EV_KEY;
      ev.raw_code = code;
      ev.raw_value = value;
      Check(c.HandleKeyboard(ev), "keyboard goes only to the editor");
    };
    press(Button::A);
    press(Button::Y);
    Check(c.view_ == View::Editor && !c.HandleKeyboard({}), "editing ignores gamepads as keyboards");
    key(KEY_SPACE);
    Check(!data.error.empty() && !c.typed_->size, "no leading space");
    key(KEY_ESC);
    Check(c.view_ == View::Overview && !c.typed_ && changes == previous_changes, "Esc cancels");
    press(Button::A);
    press(Button::Y);
    press(Button::X);
    Check(!data.error.empty() && !c.Busy(), "short entry blocked");
    key(KEY_LEFTSHIFT);
    key(KEY_W);
    key(KEY_LEFTSHIFT, 0);
    key(KEY_A);
    key(KEY_S);
    key(KEY_D);
    key(KEY_Q);
    key(KEY_E);
    key(KEY_E, 2);
    key(KEY_SPACE);
    key(KEY_CAPSLOCK);
    key(KEY_Z);
    key(KEY_CAPSLOCK);
    key(KEY_9);
    key(KEY_RIGHTSHIFT);
    key(KEY_5);
    key(KEY_RIGHTSHIFT, 0);
    key(KEY_SPACE);
    key(KEY_ENTER);
    Check(!data.error.empty() && !c.Busy(), "trailing spaces rejected");
    key(KEY_BACKSPACE);
    key(KEY_TAB);
    Check(c.revealed_ && c.typed_->size == 10, "show deliberate, repeat ignored");
    const auto old_share = passwords[0];
    key(KEY_ENTER);
    Wait(c);
    Check(passwords[1] == "Wasdqe Z9%" && passwords[0] == old_share && !data.password &&
          !c.typed_ && c.view_ == View::Overview && logins == 2,
          "typed SSH password preserves case, spaces and punctuation without touching Samba");
    press(Button::Up);
    press(Button::Y);
    press(Button::Y);
    for (int i = 0; i < 65; ++i) press(Button::A);
    Check(c.typed_->size == 64 && !data.error.empty(), "max length enforced");
    press(Button::B);
    Check(!c.typed_ && passwords[0] == old_share, "B cancellation preserves previous login");
    press(Button::Y);
    press(Button::Y);
    press(Button::A);
    c.hide_at_ = {};
    Check(c.Tick() && !c.typed_ && passwords[0] == old_share, "idle editor wiped");
    press(Button::Y);
    press(Button::Y);
    // Every character, page, erase and reveal control works without a keyboard.
    press(Button::Select);
    press(Button::A);
    press(Button::R);
    press(Button::A);
    press(Button::Right);
    press(Button::A);
    press(Button::Y);
    press(Button::Select);
    press(Button::Down);
    press(Button::A);
    press(Button::Left);
    for (int i = 0; i < 61; ++i) press(Button::A);
    Check(!c.revealed_ && c.typed_->size == 64, "manual entry masked by default");
    Preview(directory, "samba-keyboard", c);
    press(Button::Start);
    Check(c.revealed_, "deliberate check of manual text");
    Preview(directory, "samba-review", c);
    press(Button::X);
    Wait(c);
    Check(passwords[0] == "A!h" + std::string(61, 'g') && data.login_checked && logins == 3 &&
          !data.password && !c.typed_ && !c.Busy(), "complete manual controller rotation");
    fail_login = true;
    press(Button::Y);
    press(Button::X);
    Wait(c);
    Check(data.password && !data.login_checked && logins == 4 &&
          !data.error.empty() && data.error.find("private") == data.error.npos,
          "local verification failure is displayed without exposing client diagnostics");
    press(Button::B);
    fail_login = false;
    states = {"enabled-extra", "unavailable"};
    press(Button::X);
    Wait(c);
    press(Button::A);
    Check(data.status[0] == Status::Unknown && data.status[1] == Status::Unknown &&
          c.view_ == View::Overview && changes == previous_changes + 3,
          "bad or missing service status fails closed");
    Preview(directory, "unavailable", c);
    Check(c.HandleButton(Button::B), "leave for Tools");
  }
};
}  // namespace gb::ui::screens

int main(int argc, char** argv) {
  try {
#ifdef GBSHELL_TEST_SAMBA_VM
    if (argc != 2 || std::string_view(argv[1]) != "--offline-smoke") return 2;
    gb::ui::screens::NetworkAccessTest::Vm();
#else
    gb::ui::screens::NetworkAccessTest::Run(argc > 1 ? argv[1] : "");
#endif
    return 0;
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
