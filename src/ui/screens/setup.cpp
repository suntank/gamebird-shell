#include "ui/screens/setup.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <fstream>
#include <sstream>
#include <unistd.h>

#include "platform/proc.h"
#include "ui/widgets/chrome.h"
#include "ui/widgets/list.h"

namespace gb::ui::screens {
namespace {
using platform::Button;
namespace fs = std::filesystem;
constexpr std::string_view kKeyboard = "abcdefghijklmnopqrstuvwxyz0123456789-";
constexpr int kColumns = 8, kKeys = 40;
constexpr std::array<std::string_view, 6> kSteps = {
    "welcome", "wifi", "time", "name", "family", "finish"};

bool ApplyIdentity(std::string key, std::string value) {
  constexpr auto helper = "/usr/local/lib/gamebird/gamebird-identity";
  if (access(helper, X_OK) != 0) return false;
  const auto result = platform::RunProcessCapture(
      {"timeout", "20s", "sudo", "-n", helper, key, value});
  return result.process.exited_normally && result.process.exit_code == 0;
}

std::string Zone() {
  std::error_code ec;
  const auto target = fs::read_symlink("/etc/localtime", ec).string();
  const auto pos = target.find("zoneinfo/");
  if (pos == std::string::npos) return "Unknown";
  const auto zone = target.substr(pos + 9);
  return zone == "Etc/UTC" ? "UTC" : zone;
}

std::string Label(std::string value) {
  std::replace(value.begin(), value.end(), '_', ' ');
  return value;
}

int Find(const std::vector<std::string>& items, const std::string& value) {
  const auto it = std::find(items.begin(), items.end(), value);
  return it == items.end() ? 0 : static_cast<int>(it - items.begin());
}

void Center(render::Surface240& surface, int y, std::string_view text, std::uint16_t color) {
  if (widgets::MeasureReadableTextWidth(text) <= 208) {
    widgets::DrawReadableText(surface, (240 - widgets::MeasureReadableTextWidth(text)) / 2,
                              y, text, color);
  } else {
    const auto fitted = widgets::FitLabel(text, 208);
    widgets::DrawText(surface, (240 - widgets::MeasureTextWidth(fitted)) / 2, y + 2, fitted, color);
  }
}

// Eleven-pixel masks match the icons on Home. Use the large bird at both ends.
void Badge(render::Surface240& surface, const render::Theme& theme, int step) {
  constexpr int icons[][11] = {
      {0,0x0f8,0x306,0x401,0x0f8,0x104,0x202,0x070,0x088,0x020,0},
      {0x0f8,0x104,0x222,0x421,0x421,0x431,0x409,0x401,0x202,0x104,0x0f8},
      {0,0x7fc,0x402,0x401,0x5d1,0x401,0x5f1,0x401,0x402,0x7fc,0},
      {0x070,0x088,0x104,0x104,0x3fe,0x3fe,0x38e,0x3de,0x3de,0x3fe,0x1fc}};
  if (step == 0 || step == 5) {
    widgets::DrawBird(surface, {85, 44, 70, 56});
  } else {
    for (int y = 0; y < 11; ++y)
      for (int x = 0; x < 11; ++x)
        if (icons[step - 1][y] & (1 << (10 - x)))
          surface.FillRect(98 + x * 4, 50 + y * 4, 4, 4, y < 5 ? theme.text : theme.accent);
  }
  widgets::DrawSparkle(surface, 76, 74, 3, theme.gold);
  widgets::DrawSparkle(surface, 163, 59, 4, theme.gold);
  widgets::DrawSparkle(surface, 155, 86, 2, theme.accent);
}
}  // namespace

SetupController::SetupController(Apply apply)
    : apply_(apply ? std::move(apply) : ApplyIdentity) {}

bool SetupController::Open(const fs::path& data, bool replay) {
  marker_ = data / "setup-v1";
  replay_ = replay;
  step_ = Step::Welcome;
  if (!replay) {
    std::string value;
    std::ifstream(marker_) >> value;
    if (value == "done" || value == "skipped") return false;
    const auto it = std::find(kSteps.begin(), kSteps.end(), value);
    if (it != kSteps.end()) step_ = static_cast<Step>(it - kSteps.begin());
  }
  char host[256]{};
  name_ = gethostname(host, sizeof(host)) == 0 ? host : "gamebird";
  zone_ = Zone();
  active_ = true;
  connected_ = filtered_ = false;
  view_ = View::Step;
  selected_ = 0;
  error_.clear();
  return true;
}

void SetupController::Remember(const std::string& value) {
  if (replay_) return;
  std::error_code ec;
  const auto temp = marker_.string() + ".tmp";
  if (!marker_.parent_path().empty()) fs::create_directories(marker_.parent_path(), ec);
  std::ofstream out(temp);
  out << value << '\n';
  out.close();
  if (out) fs::rename(temp, marker_, ec);
  if (!out || ec) error_ = "Setup progress could not be saved";
}

void SetupController::Go(Step step) {
  view_ = View::Step;
  step_ = step;
  selected_ = 0;
  error_.clear();
  Remember(std::string(kSteps[static_cast<int>(step)]));
}

SetupController::Action SetupController::Close(bool skipped, bool nest) {
  active_ = false;
  error_.clear();
  Remember(skipped ? "skipped" : "done");
  return nest ? Action::OpenNest : Action::Finish;
}

void SetupController::ReturnFromWifi(bool connected) {
  connected_ = connected;
  selected_ = 0;
}

void SetupController::FinishWifi() {
  connected_ = true;
  Go(Step::Time);
}

void SetupController::ReturnFromFamily(bool enabled) {
  filtered_ = enabled;
  selected_ = 0;
  error_.clear();
}

void SetupController::FamilyUnavailable() { error_ = "Family filter unavailable"; }

void SetupController::BrowseZones() {
  if (regions_.empty()) {
    std::ifstream table("/usr/share/zoneinfo/zone.tab");
    std::string line;
    while (std::getline(table, line)) {
      if (line.empty() || line.front() == '#') continue;
      std::istringstream row(line);
      std::string country, coordinates, zone;
      if (!(row >> country >> coordinates >> zone)) continue;
      const auto slash = zone.find('/');
      if (slash != std::string::npos)
        zones_[zone.substr(0, slash)].push_back(zone.substr(slash + 1));
    }
    if (zones_.empty()) { error_ = "Time zone list unavailable"; return; }
    for (auto& [name, cities] : zones_) {
      std::sort(cities.begin(), cities.end());
      regions_.push_back(name);
    }
    regions_.push_back("UTC");
  }
  selected_ = Find(regions_, zone_.substr(0, zone_.find('/')));
  view_ = View::Regions;
}

void SetupController::Save(std::string value) {
  entry_ = std::move(value);
  try {
    save_ = std::async(std::launch::async, apply_, step_ == Step::Time ? "timezone" : "hostname", entry_);
  } catch (const std::system_error&) {
    error_ = "Could not start save";
  }
}

bool SetupController::Tick() {
  if (!Busy()) {
    if (!active_ || step_ != Step::Time || view_ != View::Step) return false;
    const auto now = std::time(nullptr) / 60;
    if (now == minute_) return false;
    minute_ = now;
    return true;
  }
  if (save_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
  bool saved = false;
  try {
    saved = save_.get();
  } catch (const std::exception&) {
    // Leave the choice intact for another attempt.
  }
  if (!saved) {
    error_ = "Save failed. Retry or go back";
  } else if (step_ == Step::Time) {
    zone_ = entry_;
    tzset();
    Go(Step::Name);
  } else {
    name_ = entry_;
    Go(Step::Family);
  }
  return true;
}

SetupController::Action SetupController::HandleButton(Button button) {
  if (!active_ || Busy()) return Action::None;
  error_.clear();
  if (button == Button::Start) return Close(true);
  const int vertical = button == Button::Up ? -1 : button == Button::Down ? 1 : 0;
  const int horizontal = button == Button::Left ? -1 : button == Button::Right ? 1 : 0;
  if (button == Button::B) {
    if (view_ == View::Cities) { view_ = View::Regions; selected_ = region_; }
    else if (view_ != View::Step) { view_ = View::Step; selected_ = 0; }
    else if (step_ == Step::Welcome) return Close(true);
    else Go(static_cast<Step>(static_cast<int>(step_) - 1));
    return Action::None;
  }
  if (view_ == View::Keyboard) {
    selected_ = (selected_ + kKeys + vertical * kColumns + horizontal) % kKeys;
    if (button == Button::X || (button == Button::A && selected_ == 39)) {
      if (entry_.empty() || entry_.front() == '-' || entry_.back() == '-' ||
          entry_ == "localhost" || entry_ == "localhost6")
        error_ = "Choose a valid device name";
      else Save(entry_);
    } else if (button == Button::Y || (button == Button::A && selected_ == 38)) {
      if (!entry_.empty()) entry_.pop_back();
    } else if (button == Button::A) {
      if (selected_ == 37) entry_.clear();
      else if (entry_.size() < 63) entry_ += kKeyboard[selected_];
      else error_ = "Maximum 63 characters";
    }
    return Action::None;
  }
  if (view_ == View::Regions || view_ == View::Cities) {
    const auto& items = view_ == View::Regions ? regions_ : zones_.at(regions_[region_]);
    const int count = static_cast<int>(items.size());
    if (vertical) selected_ = (selected_ + count + vertical) % count;
    if (horizontal) selected_ = std::clamp(selected_ + horizontal * 6, 0, count - 1);
    if (button == Button::A) {
      if (view_ == View::Cities) Save(regions_[region_] + "/" + items[selected_]);
      else if (items[selected_] == "UTC") Save("UTC");
      else {
        region_ = selected_;
        view_ = View::Cities;
        selected_ = zone_.starts_with(regions_[region_] + "/")
            ? Find(zones_.at(regions_[region_]), zone_.substr(regions_[region_].size() + 1)) : 0;
      }
    }
    return Action::None;
  }

  if (vertical) selected_ = 1 - selected_;
  if (button != Button::A) return Action::None;
  switch (step_) {
    case Step::Welcome:
      if (selected_) return Close(true);
      Go(Step::Wifi);
      break;
    case Step::Wifi:
      if ((selected_ == 1) == connected_) return Action::Wifi;
      Go(Step::Time);
      break;
    case Step::Time:
      if (selected_) Go(Step::Name);
      else BrowseZones();
      break;
    case Step::Name:
      if (selected_) Go(Step::Family);
      else { view_ = View::Keyboard; entry_.clear(); }
      break;
    case Step::Family:
      if ((selected_ == 1) == filtered_) return Action::Family;
      Go(Step::Finish);
      break;
    case Step::Finish:
      return Close(false, selected_ == 1);
  }
  return Action::None;
}

MenuPosition SetupController::Position() const {
  return {static_cast<int>(step_) * 4 + static_cast<int>(view_), selected_};
}

void SetupController::Draw(render::Surface240& surface, const render::Theme& theme) const {
  const auto message = Busy() ? "Saving..." : error_;
  if (view_ == View::Regions || view_ == View::Cities) {
    const bool city = view_ == View::Cities;
    widgets::DrawMenuFrame(surface, theme, city ? Label(regions_[region_]) : "TIME ZONE");
    const auto& items = city ? zones_.at(regions_[region_]) : regions_;
    std::vector<std::string> labels;
    for (const auto& item : items) labels.push_back(Label(item));
    widgets::DrawContentText(surface, 16, 37,
        city ? "Choose a nearby city" : "Choose your region", theme.gold);
    widgets::DrawList(surface, 16, 52, 208, 138, 23, labels, selected_, theme);
    widgets::DrawContentText(surface, 16, 195, message.empty() ? "Left / Right to page" : message,
                             message.empty() ? theme.text_dim : theme.gold);
    widgets::DrawMenuFooter(surface, theme, city ? "A:SAVE B:BACK" : "A:SELECT B:BACK");
    return;
  }
  if (view_ == View::Keyboard) {
    widgets::DrawMenuFrame(surface, theme, "DEVICE NAME");
    widgets::DrawContentText(surface, 16, 37, "Letters, numbers and hyphens", theme.text_dim);
    surface.FillRect(16, 52, 208, 31, theme.bg);
    surface.StrokeRect(16, 52, 208, 31, theme.panel_border);
    if (entry_.empty())
      widgets::DrawContentText(surface, 22, 64, "Now " + name_, theme.text_dim);
    else {
      const std::string_view text = entry_;
      widgets::DrawText(surface, 22, entry_.size() > 32 ? 58 : 64, text.substr(0, 32), theme.text, 1, true);
      if (text.size() > 32) widgets::DrawText(surface, 22, 69, text.substr(32), theme.text, 1, true);
    }
    for (int i = 0; i < kKeys; ++i) {
      const int x = 17 + (i % kColumns) * 26, y = 89 + (i / kColumns) * 20;
      if (i == selected_) widgets::DrawSelection(surface, theme, {x, y, 24, 18});
      else surface.FillRect(x, y, 24, 18, theme.panel);
      const std::string glyph = i == 39 ? "OK" : i == 38 ? "DEL" : i == 37 ? "CLR" :
          std::string(1, kKeyboard[i]);
      widgets::DrawText(surface, x + 12 - widgets::MeasureTextWidth(glyph) / 2, y + 5,
                        glyph, i == 39 ? theme.success : theme.text, 1, true);
    }
    widgets::DrawContentText(surface, 16, 194, message, theme.gold);
    widgets::DrawMenuFooter(surface, theme, "A:TYPE Y:DEL X:SAVE B:BACK");
    return;
  }

  const int step = static_cast<int>(step_);
  constexpr std::string_view titles[] = {"WELCOME", "WI-FI", "TIME ZONE", "DEVICE NAME",
                                          "FAMILY FILTER", "ALL SET"};
  widgets::DrawMenuFrame(surface, theme, titles[step]);
  for (int i = 0; i < 6; ++i)
    surface.FillRect(16 + i * 35, 36, 33, 4,
                     i == step ? theme.gold : i < step ? theme.accent : theme.panel_border);
  Badge(surface, theme, step);
  std::string first, second;
  std::vector<std::string> choices;
  switch (step_) {
    case Step::Welcome:
      first = "Welcome to Game Bird!";
      second = "Revisit in Settings";
      choices = {"Get started", "Skip setup"};
      break;
    case Step::Wifi:
      first = connected_ ? "Wi-Fi connected" : "Get games from Nest";
      second = connected_ ? "Ready to continue" : "Wi-Fi is optional";
      if (connected_) choices = {"Continue", "Change network"};
      else choices = {"Set up Wi-Fi", "Skip this step"};
      break;
    case Step::Time: {
      const std::time_t now = std::time(nullptr);
      std::tm local{};
      char clock[32]{};
      if (localtime_r(&now, &local)) std::strftime(clock, sizeof(clock), "%H:%M   %d %b", &local);
      first = clock;
      second = Label(zone_);
      choices = {"Choose time zone", "Keep time zone"};
      break;
    }
    case Step::Name:
      first = "Your network name";
      second = name_;
      choices = {"Rename Game Bird", "Keep this name"};
      break;
    case Step::Family:
      first = filtered_ ? "Family filter is on" : "Hide mature games";
      second = filtered_ ? "PIN required in Nest" : "Use a PIN in Nest";
      if (filtered_) choices = {"Continue", "Manage filter"};
      else choices = {"Open family filter", "Continue"};
      break;
    case Step::Finish:
      first = "Find games in Nest";
      second = "For Samba, open Tools";
      choices = {replay_ ? "Back to Settings" : "Go to Home", "Open Nest"};
      break;
  }
  Center(surface, 103, first, theme.text);
  Center(surface, 122, message.empty() ? second : message, message.empty() ? theme.text_dim : theme.gold);
  widgets::DrawList(surface, 16, 144, 208, 56, 28, choices, selected_, theme);
  widgets::DrawMenuFooter(surface, theme, step_ == Step::Welcome ? "A:SELECT B:SKIP" :
      step_ == Step::Finish ? "A:SELECT B:BACK" : "A:SELECT B:BACK START:SKIP");
}
}  // namespace gb::ui::screens
