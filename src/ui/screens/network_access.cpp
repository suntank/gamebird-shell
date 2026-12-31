#include "ui/screens/network_access.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <linux/input-event-codes.h>
#include <net/if.h>
#include <string.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <string_view>
#include <utility>

#include "ui/screens/access_words.h"
#include "ui/screens/home.h"
#include "ui/widgets/chrome.h"
#include "ui/widgets/list.h"

namespace gb::ui::screens {
namespace {
using namespace std::chrono_literals;
using platform::Button;

constexpr std::array kService{"samba", "ssh"};
constexpr std::array kTitle{"Samba ROM share", "SSH admin login"};

std::string LocalAddress() {
  ifaddrs* list = nullptr;
  if (getifaddrs(&list) != 0) return {};
  std::unique_ptr<ifaddrs, decltype(&freeifaddrs)> addresses(list, freeifaddrs);
  std::string fallback;
  for (auto* item = list; item; item = item->ifa_next) {
    if (!item->ifa_addr || item->ifa_addr->sa_family != AF_INET ||
        !(item->ifa_flags & IFF_UP) || (item->ifa_flags & IFF_LOOPBACK)) continue;
    char ip[INET_ADDRSTRLEN];
    const auto& addr = reinterpret_cast<sockaddr_in*>(item->ifa_addr)->sin_addr;
    if (!inet_ntop(AF_INET, &addr, ip, sizeof(ip))) continue;
    if (std::string_view(item->ifa_name) == "wlan0") return ip;
    if (fallback.empty()) fallback = ip;
  }
  return fallback;
}

// The shell's normal menu font uppercases text. Preserve case for commands,
// share names and the login so owners can type exactly what they see.
void DrawAddress(render::Surface240& surface, const render::Theme& theme,
                 bool ssh, const std::string& ip, int y) {
  if (ip.empty()) {
    widgets::DrawText(surface, 24, y, "No network address", theme.gold);
    widgets::DrawText(surface, 24, y + 16, "Connect in Tools > Wi-Fi", theme.text);
  } else if (ssh) {
    widgets::DrawText(surface, 24, y, "Run in a terminal", theme.text_dim);
    widgets::DrawText(surface, 24, y + 16, "ssh gamebird@" + ip, theme.text, 1, true);
  } else {
    widgets::DrawText(surface, 24, y - 7, "Windows", theme.text_dim);
    widgets::DrawText(surface, 24, y + 4, "\\\\" + ip + "\\GameBird", theme.text, 1, true);
    widgets::DrawText(surface, 24, y + 18, "Mac / Linux", theme.text_dim);
    widgets::DrawText(surface, 24, y + 29, "smb://" + ip + "/GameBird", theme.text, 1, true);
  }
}

}  // namespace

NetworkAccessController::Password::~Password() {
  explicit_bzero(line.data(), line.size());
}

bool NetworkAccessController::Password::Generate() {
  // Four independent groups at just under 20 bits each. Reject the excess
  // of the 20-bit range instead of biasing any of the short English words.
  constexpr std::string_view symbols = "-+@#!$%?=&";
  static_assert(symbols.size() == 10 && kAccessWords.size() == 1024);
  for (int i = 0; i < 4; ++i) {
    std::uint32_t value;
    do {
      if (getentropy(&value, sizeof(value)) != 0) return false;
      value &= (1u << 20) - 1;
    } while (value >= kAccessWords.size() * 1000);
    for (char ch : kAccessWords[value / 1000]) line[size++] = ch;
    line[size++] = '0' + value / 100 % 10;
    line[size++] = '0' + value / 10 % 10;
    line[size++] = symbols[value % 10];
    if (i == 1) wrap = size;
  }
  return true;
}

NetworkAccessController::Snapshot NetworkAccessController::Run(
    Runner runner, int selected, Action action, std::unique_ptr<Password> typed) {
  Snapshot result;
  const auto call = [&](int index, std::string_view verb, std::string_view input = {}) {
    return runner({"/usr/bin/timeout", "-k", "3s", verb == "status" ? "6s" : "60s",
                   "/usr/bin/sudo", "-n", "/usr/local/lib/gamebird/gamebird-access",
                   kService[index], std::string(verb)}, input);
  };
  if (action == Action::Enable || action == Action::Replace) {
    const bool generate = !typed;
    if (generate) typed = std::make_unique<Password>();
    if (generate && !typed->Generate()) {
      result.error = "Could not generate a password";
    } else {
      typed->line[typed->size] = '\n';
      const std::string_view line(typed->line.data(), typed->size + 1);
      if (call(selected, "enable", line).process.exit_code == 0) {
        if (selected == 0) {
          // Test the actual account and share as the shell user. The login
          // file is an anonymous stdin memfd, never a path, log or argument.
          // A successful local session does not establish LAN connectivity.
          constexpr std::string_view prefix = "username = gamebird\npassword = ";
          struct Login {
            std::array<char, prefix.size() + 65> bytes{};
            ~Login() { explicit_bzero(bytes.data(), bytes.size()); }
          } login;
          std::copy(prefix.begin(), prefix.end(), login.bytes.begin());
          std::copy(line.begin(), line.end(), login.bytes.begin() + prefix.size());
          result.login_checked = runner(
              {"/usr/bin/timeout", "-k", "2s", "10s", "/usr/bin/smbclient",
               "//127.0.0.1/GameBird", "-A", "/dev/stdin", "-c", "pwd"},
              {login.bytes.data(), prefix.size() + line.size()}).process.exit_code == 0;
          if (!result.login_checked) result.error = "Login check failed. Y to reset";
        }
        if (generate) result.password = std::move(typed);
      } else {
        result.error = "Setup failed. Try again";
      }
    }
    typed.reset();
  } else if (action == Action::Disable && call(selected, "disable").process.exit_code != 0) {
    result.error = "Could not turn off. Check again";
  }

  // Re-read both services even after a failed change. Never infer that an
  // inaccessible service is off, or render the helper's diagnostic output.
  for (int i = 0; i < static_cast<int>(kService.size()); ++i) {
    auto response = call(i, "status");
    if (response.process.exit_code != 0) continue;
    while (response.output.ends_with('\n') || response.output.ends_with('\r'))
      response.output.pop_back();
    if (response.output == "enabled") result.status[i] = Status::On;
    if (response.output == "disabled") result.status[i] = Status::Off;
    if (response.output == "failed") result.status[i] = Status::Failed;
  }
  if (action == Action::Disable && result.status[selected] != Status::Off)
    result.error = "Could not verify off. Check again";
  result.ip = LocalAddress();
  return result;
}

void NetworkAccessController::Start(Action action) {
  action_ = action;
  view_ = View::Overview;
  data_ = {};
  try {
    work_ = std::async(std::launch::async, Run, runner_, selected_, action, std::move(typed_));
  } catch (const std::system_error&) {
    typed_.reset();
    data_.error = "Could not start. Try again";
  }
}

void NetworkAccessController::Open() {
  if (Busy()) return;
  typed_.reset();
  selected_ = 0;
  Start(Action::Refresh);
}

void NetworkAccessController::HidePassword() {
  if (view_ == View::Editor) data_.error.clear();
  typed_.reset();
  data_.password.reset();
  view_ = View::Overview;
}

bool NetworkAccessController::Tick() {
  using Clock = std::chrono::steady_clock;
  if ((view_ == View::Password || view_ == View::Editor) && Clock::now() >= hide_at_) {
    HidePassword();
    return true;
  }
  if (!Busy() || work_.wait_for(0s) != std::future_status::ready) return false;
  try {
    data_ = work_.get();
  } catch (const std::exception&) {
    data_.error = "Network check failed. Try again";
  }
  if (data_.password) {
    hide_at_ = Clock::now() + 5min;
    view_ = View::Password;
  }
  return true;
}

MenuPosition NetworkAccessController::Position() const {
  return {view_ == View::Confirm ? 1 : 0, selected_};
}

void NetworkAccessController::Type(char ch) {
  data_.error.clear();
  hide_at_ = std::chrono::steady_clock::now() + 5min;
  if (typed_->size >= 64) data_.error = "Maximum 64 characters";
  else if (ch == ' ' && !typed_->size) data_.error = "No leading space";
  else typed_->line[typed_->size++] = ch;
}

void NetworkAccessController::Edit(Button button) {
  hide_at_ = std::chrono::steady_clock::now() + 5min;
  data_.error.clear();
  switch (button) {
    case Button::Left:  key_ = key_ / 6 * 6 + (key_ + 5) % 6; break;
    case Button::Right: key_ = key_ / 6 * 6 + (key_ + 1) % 6; break;
    case Button::Up: key_ = (key_ + 30) % 36; break;
    case Button::Down: key_ = (key_ + 6) % 36; break;
    case Button::L: page_ = (page_ + 2) % 3; break;
    case Button::R:
    case Button::Select: page_ = (page_ + 1) % 3; break;
    case Button::Start: revealed_ = !revealed_; break;
    case Button::A: Type(kWifiKeyboardPages[page_][key_]); break;
    case Button::B: HidePassword(); break;
    case Button::Y:
      if (typed_->size) typed_->line[--typed_->size] = 0;
      break;
    case Button::X:
      if (typed_->size < 10) data_.error = "Use at least 10 characters";
      else if (typed_->Text().back() == ' ') data_.error = "Remove trailing space";
      else Start(action_);
      break;
    default: break;
  }
}

bool NetworkAccessController::HandleKeyboard(const platform::InputEvent& event) {
  if (view_ != View::Editor || !event.is_keyboard || event.raw_type != EV_KEY) return false;
  const auto code = event.raw_code;
  if (code == KEY_LEFTSHIFT) left_shift_ = event.raw_value != 0;
  if (code == KEY_RIGHTSHIFT) right_shift_ = event.raw_value != 0;
  if (event.raw_value != 1) return true;  // Consume releases and auto-repeat.
  const bool shift = left_shift_ || right_shift_;
  if (code == KEY_CAPSLOCK) caps_lock_ = !caps_lock_;
  else if (code == KEY_ENTER || code == KEY_KPENTER) Edit(Button::X);
  else if (code == KEY_BACKSPACE) Edit(Button::Y);
  else if (code == KEY_ESC) Edit(Button::B);
  else if (code == KEY_TAB) Edit(Button::Start);
  else if (code == KEY_SPACE) Type(' ');
  else {
    // evdev supplies physical key positions. The editor labels its US layout
    // and the on-screen keyboard is always available, including in TV mode.
    struct Row { unsigned first; std::string_view normal, shifted; };
    static constexpr Row rows[] = {
        {KEY_1, "1234567890-=", "!@#$%^&*()_+"},
        {KEY_Q, "qwertyuiop[]", "QWERTYUIOP{}"},
        {KEY_A, "asdfghjkl;'\x60", "ASDFGHJKL:\"~"},
        {KEY_BACKSLASH, "\\", "|"},
        {KEY_Z, "zxcvbnm,./", "ZXCVBNM<>?"},
    };
    for (const auto& row : rows) {
      const unsigned index = code - row.first;
      if (index >= row.normal.size()) continue;
      const char c = row.normal[index];
      const bool upper = shift != (caps_lock_ && c >= 'a' && c <= 'z');
      Type(upper ? row.shifted[index] : c);
      break;
    }
  }
  return true;
}

bool NetworkAccessController::HandleButton(Button button) {
  if (Busy()) return button == Button::B && action_ == Action::Refresh;
  if (view_ == View::Password) {
    if (button == Button::B || button == Button::A) HidePassword();
    if (button == Button::X) hide_at_ = std::chrono::steady_clock::now() + 5min;
    return false;
  }
  if (view_ == View::Editor) {
    Edit(button);
    return false;
  }
  if (view_ == View::Confirm) {
    if (button == Button::B) view_ = View::Overview;
    if (button == Button::Y && action_ != Action::Disable) {
      view_ = View::Editor;
      typed_ = std::make_unique<Password>();
      key_ = page_ = 0;
      caps_lock_ = left_shift_ = right_shift_ = revealed_ = false;
      hide_at_ = std::chrono::steady_clock::now() + 5min;
      data_.error.clear();
    }
    if (button == Button::X) Start(action_);
    return false;
  }
  const auto status = data_.status[selected_];
  if (button == Button::B) return true;
  if (button == Button::Up || button == Button::Down) {
    selected_ = 1 - selected_;
    data_.error.clear();
  } else if (button == Button::X) {
    Start(Action::Refresh);
  } else if (button == Button::A && status != Status::Unknown) {
    view_ = View::Confirm;
    action_ = status == Status::Off ? Action::Enable : Action::Disable;
  } else if (button == Button::Y && (status == Status::On || status == Status::Failed)) {
    view_ = View::Confirm;
    action_ = Action::Replace;
  }
  return false;
}

void NetworkAccessController::DrawEditor(render::Surface240& surface, const render::Theme& theme) const {
  using namespace widgets;
  DrawMenuFrame(surface, theme, selected_ ? "SSH PASSWORD" : "SAMBA PASSWORD");
  if (!data_.error.empty()) {
    DrawText(surface, 16, 35, data_.error, theme.gold);
  } else {
    DrawText(surface, 16, 35, caps_lock_ ? "US keyboard - Caps Lock" :
             "10-64 chars / US keyboard", theme.text_dim);
    const auto count = std::to_string(typed_->size) + "/64";
    DrawText(surface, 224 - MeasureTextWidth(count), 35, count, theme.accent);
  }
  surface.FillRect(16, 48, 208, 27, theme.bg);
  surface.StrokeRect(16, 48, 208, 27, theme.panel_border);
  constexpr std::string_view mask = "********************************";
  for (int row = 0; row < 2 && typed_->size > row * mask.size(); ++row) {
    const auto text = typed_->Text().substr(row * mask.size(), mask.size());
    DrawText(surface, 24, 53 + 11 * row, revealed_ ? text : mask.substr(0, text.size()),
             theme.text, 1, true);
  }
  DrawText(surface, 16, 82, page_ == 0 ? "abc" : page_ == 1 ? "ABC" : "#?!", theme.gold, 1, true);
  DrawText(surface, 48, 82, revealed_ ? "Select:Page  Start:Hide" :
           "Select:Page  Start:Show", theme.text);
  const auto keys = kWifiKeyboardPages[page_];
  for (int i = 0; i < static_cast<int>(keys.size()); ++i) {
    const int x = 19 + (i % 6) * 34;
    const int y = 96 + (i / 6) * 18;
    const bool active = i == key_;
    surface.FillRect(x, y, 32, 16, active ? theme.gold : theme.bg);
    surface.StrokeRect(x, y, 32, 16, active ? theme.gold : theme.panel_border);
    const auto label = keys[i] == ' ' ? std::string_view("Space") : keys.substr(i, 1);
    DrawText(surface, x + (32 - MeasureTextWidth(label)) / 2, y + 4, label,
             active ? theme.bg : theme.text, 1, true);
  }
  DrawMenuFooter(surface, theme, "A:TYPE Y:DEL X:SAVE B:CANCEL");
}

void NetworkAccessController::Draw(render::Surface240& surface, const render::Theme& theme) const {
  using namespace widgets;
  const bool ssh = selected_ == 1;
  const auto status = data_.status[selected_];
  const auto panel = [&](int y, int h) {
    surface.FillRect(16, y, 208, h, theme.bg);
    surface.StrokeRect(16, y, 208, h, theme.panel_border);
  };
  if (Busy()) {
    const bool checking = action_ == Action::Refresh;
    DrawMenuFrame(surface, theme, "NETWORK ACCESS");
    DrawReadableText(surface, 20, 88, checking ? "Checking services..." : kTitle[selected_], theme.text);
    if (!checking)
      DrawContentText(surface, 20, 114, action_ == Action::Disable ? "Turning off..." :
                      action_ == Action::Replace ? "Changing password..." : "Turning on...", theme.accent);
    DrawMenuFooter(surface, theme, checking ? "B:TOOLS" : "PLEASE WAIT");
    return;
  }
  if (view_ == View::Editor) return DrawEditor(surface, theme);
  if (view_ == View::Confirm) {
    const bool disabling = action_ == Action::Disable;
    const bool replacing = action_ == Action::Replace;
    DrawMenuFrame(surface, theme, ssh ? "SSH ADMIN" : "SAMBA ROMS");
    DrawReadableText(surface, 16, 46, disabling ? "Turn off access?" :
                     replacing ? "Replace password?" : "Turn on access?", theme.gold);
    panel(70, 89);
    if (disabling) {
      DrawContentText(surface, 24, 87, ssh ? "Stop new SSH logins." : "Stop sharing ROM folders.", theme.text);
      DrawContentText(surface, 24, 108, ssh ? "May disconnect active sessions." :
                      "Finish copying files first.", theme.text);
    } else {
      DrawContentText(surface, 24, 83, ssh ? "Grants full admin access." :
                      "Allows writing to ROM folders.", theme.text);
      DrawContentText(surface, 24, 102, replacing ? "Replaces the old password." :
                      "Stays on after restart.", theme.text);
      DrawContentText(surface, 24, 121, replacing ? "Disconnects current users." :
                      "Use only on trusted networks.", theme.text_dim);
      DrawContentText(surface, 24, 141, "X generates a new password.", theme.accent);
    }
    DrawContentText(surface, 16, 181, disabling ? "You can turn it on again later." :
                    "Y lets you type your own.", theme.text);
    DrawMenuFooter(surface, theme, disabling ? "X:TURN-OFF B:CANCEL" :
                   "X:GENERATE Y:TYPE B:CANCEL");
    return;
  }
  if (view_ == View::Password) {
    DrawMenuFrame(surface, theme, ssh ? "SSH LOGIN" : "SAMBA LOGIN");
    DrawText(surface, 16, 42, "USER", theme.text_dim);
    DrawText(surface, 55, 38, "gamebird", theme.text, 2, true);
    if (!ssh && data_.login_checked)
      DrawText(surface, 161, 42, "Local OK", theme.success);
    DrawText(surface, 16, 61, "Type both lines without spaces", theme.text);
    panel(75, 45);
    const auto& password = *data_.password;
    DrawText(surface, 24, 81, password.Text().substr(0, password.wrap), theme.gold, 2, true);
    DrawText(surface, 24, 100, password.Text().substr(password.wrap), theme.gold, 2, true);
    DrawText(surface, 16, 129, "Save now. Hides in 5 minutes.", theme.text_dim);
    if (status == Status::On && (ssh || data_.login_checked)) {
      DrawAddress(surface, theme, ssh, data_.ip, 159);
    } else {
      DrawContentText(surface, 16, 155, ssh ? "Could not verify access." :
                      "Local login check failed.", theme.gold);
      DrawContentText(surface, 16, 171, "B to hide, Y to reset.", theme.text);
    }
    DrawMenuFooter(surface, theme, "X:MORE-TIME B:HIDE");
    return;
  }

  DrawMenuFrame(surface, theme, "NETWORK ACCESS");
  std::vector<std::string> rows;
  for (int i = 0; i < static_cast<int>(kService.size()); ++i) {
    rows.push_back(std::string(kTitle[i]) + (data_.status[i] == Status::On ? ": ON" :
                   data_.status[i] == Status::Off ? ": OFF" :
                   data_.status[i] == Status::Failed ? " - FAILED" : " - UNKNOWN"));
  }
  DrawList(surface, 16, 40, 208, 62, 31, rows, selected_, theme, ListStyle::Options);
  panel(111, 73);
  if (status == Status::On) {
    DrawText(surface, 24, 122, "USER", theme.text_dim);
    DrawText(surface, 61, 122, "gamebird", theme.success, 1, true);
    DrawAddress(surface, theme, ssh, data_.ip, 143);
  } else if (status == Status::Off) {
    DrawReadableText(surface, 24, 123, ssh ? "Remote terminal" : "Copy ROMs over Wi-Fi", theme.accent);
    DrawText(surface, 24, 146, ssh ? "Full admin access to GameBird." :
             "Open the share on a computer.", theme.text);
    DrawText(surface, 24, 162, ssh ? "Uses a new login password." :
             "Copy files by system.", theme.text);
  } else if (status == Status::Failed) {
    DrawText(surface, 24, 126, "Enabled but not running.", theme.gold);
    DrawText(surface, 24, 146, "May start on next boot.", theme.text);
    DrawText(surface, 24, 162, "Turn off or set a new password.", theme.text_dim);
  } else {
    DrawText(surface, 24, 126, "Can't check this service.", theme.gold);
    DrawText(surface, 24, 146, "Press X to try again.", theme.text);
    DrawText(surface, 24, 162, "Check for system updates.", theme.text_dim);
  }
  if (!data_.error.empty()) DrawContentText(surface, 16, 194, data_.error, theme.gold);
  else if (status == Status::On)
    DrawText(surface, 16, 194, !ssh && data_.login_checked ? "Local login OK. Y to replace" :
             "Forgot password? Y to replace", theme.text_dim);
  else if (status == Status::Off) DrawText(surface, 16, 194, "Use only on trusted networks", theme.text_dim);
  DrawMenuFooter(surface, theme, status == Status::On || status == Status::Failed ?
                 "A:OFF Y:NEW-PASS X:CHECK B:BACK" :
                 status == Status::Off ? "A:ON X:CHECK B:TOOLS" : "X:CHECK B:TOOLS");
}

}  // namespace gb::ui::screens
