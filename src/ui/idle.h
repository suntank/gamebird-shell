#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <utility>
#include <vector>
#include "render/surface_240.h"
#include "ui/ui_state.h"

namespace gb::ui {
bool IdleScreen(Screen screen);

// Activity is independent of menu animations, HUD polling and the home bird.
class IdleDisplay {
 public:
  enum class Mode { Menu, Saver, Sleep };
  explicit IdleDisplay(std::uint64_t now) : last_(now) {}
  void Reset(std::uint64_t now) { last_ = now; }
  Mode Update(std::uint64_t now, bool allowed, int minutes, platform::InputFrame& frame);
  Mode mode() const { return mode_; }
 private:
  std::uint64_t last_;
  Mode mode_ = Mode::Menu;
  std::set<std::pair<std::string, std::uint16_t>> waking_;
};

// A seek table lets slow displays skip directly to the current frame. Only one
// compressed RGB565 frame is resident. No sound device, child or worker thread.
class IdleMovie {
 public:
  bool Open(const std::filesystem::path& file, std::uint64_t now);
  void Close();
  bool Render(std::uint64_t now, render::Surface240& frame);
  int WaitMs(std::uint64_t now) const;
 private:
  static constexpr std::uint64_t loop_ms = 36000;
  std::ifstream file_;
  std::vector<std::uint32_t> offsets_;
  std::vector<unsigned char> compressed_;
  std::uint64_t started_ = 0, next_ = 0;
};
}  // namespace gb::ui
