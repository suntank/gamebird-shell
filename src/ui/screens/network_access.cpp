#include "ui/screens/network_access.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <string.h>
#include <unistd.h>

#include <chrono>
#include <string_view>
#include <utility>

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

NetworkAccessController::Snapshot NetworkAccessController::Run(
    Runner runner, int selected, Action action) {
  Snapshot result;
  const auto call = [&](int index, std::string_view verb, std::string_view input = {}) {
    return runner({"/usr/bin/timeout", "-k", "3s", verb == "status" ? "6s" : "60s",
                   "/usr/bin/sudo", "-n", "/usr/local/lib/gamebird/gamebird-access",
                   kService[index], std::string(verb)}, input);
  };
  if (action == Action::Enable || action == Action::Replace) {
    // 80 random bits. Skip I, O, 0 and 1 on the handheld's small display.
    constexpr std::string_view alphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    static_assert(alphabet.size() == 32);
    auto password = std::make_unique<Password>();
    auto& line = password->line;
    if (getentropy(line.data(), line.size() - 1) != 0) {
      result.error = "Could not generate a password";
    } else {
      for (auto& ch : line) ch = alphabet[static_cast<unsigned char>(ch) % alphabet.size()];
      line.back() = '\n';
      if (call(selected, "enable", {line.data(), line.size()}).process.exit_code == 0) {
        result.password = std::move(password);
      } else {
        result.error = "Setup failed. Try again";
      }
    }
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
    work_ = std::async(std::launch::async, Run, runner_, selected_, action);
  } catch (const std::system_error&) {
    data_.error = "Could not start. Try again";
  }
}

void NetworkAccessController::Open() {
  if (Busy()) return;
  selected_ = 0;
  Start(Action::Refresh);
}

void NetworkAccessController::HidePassword() {
  data_.password.reset();
  view_ = View::Overview;
}

bool NetworkAccessController::Tick() {
  using Clock = std::chrono::steady_clock;
  if (view_ == View::Password && Clock::now() >= hide_at_) {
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
    hide_at_ = Clock::now() + 90s;
    view_ = View::Password;
  }
  return true;
}

MenuPosition NetworkAccessController::Position() const {
  // Dismissing a password should replace its frame immediately. A page
  // transition would retain a snapshot of the login in MenuMotion.
  return {view_ == View::Confirm ? 1 : 0, selected_};
}

bool NetworkAccessController::HandleButton(Button button) {
  if (Busy()) return button == Button::B && action_ == Action::Refresh;
  if (view_ == View::Password) {
    if (button == Button::B || button == Button::A) HidePassword();
    return false;
  }
  if (view_ == View::Confirm) {
    if (button == Button::B) view_ = View::Overview;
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
      DrawContentText(surface, 24, 105, replacing ? "The old password" :
                      "A new password", theme.text);
      DrawContentText(surface, 24, 120, replacing ? "will stop working." :
                      "will appear once.", theme.text);
      DrawContentText(surface, 24, 141, replacing ? "Disconnects current users." :
                      "Stays on after restart.", theme.text_dim);
    }
    DrawContentText(surface, 16, 181, disabling ? "You can turn it on again later." :
                    "Use only on trusted networks.", theme.text_dim);
    DrawMenuFooter(surface, theme, disabling ? "X:TURN-OFF B:CANCEL" :
                   replacing ? "X:REPLACE B:CANCEL" : "X:TURN-ON B:CANCEL");
    return;
  }
  if (view_ == View::Password) {
    DrawMenuFrame(surface, theme, ssh ? "SSH LOGIN" : "SAMBA LOGIN");
    DrawText(surface, 16, 43, "USER", theme.text_dim);
    DrawText(surface, 62, 39, "gamebird", theme.text, 2, true);
    DrawText(surface, 16, 69, "New password", theme.text_dim);
    panel(82, 32);
    DrawText(surface, 24, 91, {data_.password->line.data(), 16}, theme.gold, 2);
    DrawText(surface, 16, 124, "Save it now. Hides after 90s.", theme.text_dim);
    if (status == Status::On) {
      DrawAddress(surface, theme, ssh, data_.ip, 155);
    } else {
      DrawContentText(surface, 16, 155, "Could not verify access.", theme.gold);
      DrawContentText(surface, 16, 171, "Check again before connecting.", theme.text);
    }
    DrawMenuFooter(surface, theme, "B:HIDE");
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
  else if (status == Status::On) DrawText(surface, 16, 194, "Y replaces this password", theme.text_dim);
  else if (status == Status::Off) DrawText(surface, 16, 194, "Use only on trusted networks", theme.text_dim);
  DrawMenuFooter(surface, theme, status == Status::On || status == Status::Failed ?
                 "A:OFF Y:NEW-PASS X:CHECK B:BACK" :
                 status == Status::Off ? "A:ON X:CHECK B:TOOLS" : "X:CHECK B:TOOLS");
}

}  // namespace gb::ui::screens
