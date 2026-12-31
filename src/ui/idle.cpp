#include "ui/idle.h"
#include <algorithm>
#include <linux/input.h>
#include <zlib.h>

namespace gb::ui {
bool IdleScreen(Screen screen) {
  switch (screen) {
    case Screen::Home: case Screen::Systems: case Screen::GameList:
    case Screen::Details: case Screen::GameMenu: case Screen::SystemMenu:
    case Screen::Settings: case Screen::Tools: case Screen::LaunchOptions:
    case Screen::Nest: return true;
    default: return false;
  }
}

IdleDisplay::Mode IdleDisplay::Update(std::uint64_t now, bool allowed, int minutes,
                                      platform::InputFrame& frame) {
  const bool input = !frame.events.empty() || !frame.pressed.empty();
  const bool wake = mode_ != Mode::Menu && input;
  if (!allowed || input) Reset(now);
  // A release matters too (Start, Select and B can act on release). Evdev
  // axes emit once per direction change. SDL only forwards initial presses.
  if (wake || !waking_.empty()) {
    std::erase_if(frame.events, [&](const platform::InputEvent& event) {
      if (event.raw_type != EV_KEY) return wake;
      const auto key = std::make_pair(event.device_path, event.raw_code);
      if (event.raw_value == 0) {
        const bool consumed = waking_.erase(key) != 0;
        return wake || consumed;
      }
      if (wake) waking_.insert(key);
      // A new down after a disconnect with a lost release is a new gesture.
      else if (event.raw_value == 1) waking_.erase(key);
      return waking_.contains(key);
    });
    frame.pressed.clear();
  }
  const auto elapsed = now - last_;
  // With a 10 minute delay play at least one full loop before power-down.
  if (elapsed >= (minutes == 10 ? 660000u : 600000u)) mode_ = Mode::Sleep;
  else if (minutes > 0 && elapsed >= 60000u * minutes) mode_ = Mode::Saver;
  else mode_ = Mode::Menu;
  return mode_;
}

bool IdleMovie::Open(const std::filesystem::path& file, std::uint64_t now) {
  Close();
  file_.open(file, std::ios::binary | std::ios::ate);
  const auto size = file_.tellg();
  file_.seekg(0);
  // Little-endian 240 x 240 RGB565 on the Pi and x86 preview hosts.
  char tag[4];
  std::uint32_t count = 0;
  if (!file_.read(tag, 4) || std::string_view(tag, 4) != "GBV2" ||
      !file_.read(reinterpret_cast<char*>(&count), 4) || !count || count > 2160) {
    Close(); return false;
  }
  offsets_.resize(count + 1);
  if (!file_.read(reinterpret_cast<char*>(offsets_.data()), offsets_.size() * 4) ||
      offsets_.front() != 8 + offsets_.size() * 4 || offsets_.back() != size) {
    Close(); return false;
  }
  for (std::size_t i = 1; i < offsets_.size(); ++i) {
    if (offsets_[i] <= offsets_[i-1] || offsets_[i] - offsets_[i-1] > 120000) {
      Close(); return false;
    }
  }
  next_ = started_ = now;
  return true;
}

void IdleMovie::Close() {
  if (file_.is_open()) file_.close();
  file_.clear();
  offsets_.clear();
  std::vector<unsigned char>().swap(compressed_);
}

int IdleMovie::WaitMs(std::uint64_t now) const {
  if (offsets_.empty()) return 250;
  return now >= next_ ? 0 : static_cast<int>(std::min<std::uint64_t>(250, next_ - now));
}

bool IdleMovie::Render(std::uint64_t now, render::Surface240& frame) {
  if (offsets_.empty() || now < next_) return false;
  const auto count = offsets_.size() - 1;
  const auto elapsed = (now - started_) % loop_ms;
  const auto i = elapsed * count / loop_ms;
  next_ = now - elapsed + ((i + 1) * loop_ms + count - 1) / count;
  compressed_.resize(offsets_[i+1] - offsets_[i]);
  if (file_.tellg() != offsets_[i]) file_.seekg(offsets_[i]);
  frame.ClearDirtyRects();
  frame.Clear(0);
  uLongf bytes = 240 * 240 * 2;
  if (!file_.read(reinterpret_cast<char*>(compressed_.data()), compressed_.size()) ||
      uncompress(reinterpret_cast<Bytef*>(frame.Pixels()), &bytes,
                 compressed_.data(), compressed_.size()) != Z_OK || bytes != 240 * 240 * 2) {
    frame.Clear(0);
    Close();
  }
  return true;
}
}  // namespace gb::ui
