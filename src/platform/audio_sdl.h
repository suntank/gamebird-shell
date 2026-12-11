#pragma once

#include <cstdint>
#include <future>
#include <optional>
#include <vector>

namespace gb::platform {

enum class MenuCue { Move, Open, Back, Toggle, Reward, Unavailable };

// Signed 16-bit mono at 48 kHz. Kept independent of the output device so
// cue envelopes can be checked without playing through the host speakers.
std::vector<std::int16_t> SynthesizeMenuCue(MenuCue cue);

class MenuAudio {
 public:
  MenuAudio() = default;
  ~MenuAudio();
  MenuAudio(const MenuAudio&) = delete;
  MenuAudio& operator=(const MenuAudio&) = delete;

  void Prepare();
  bool Opening() const;
  bool Play(MenuCue cue, std::uint64_t now);
  int Update(std::uint64_t now, int wait_ms);
  void Close();

 private:
  std::uint32_t device_ = 0;
  std::uint64_t retry_after_ = 0;
  std::uint64_t last_use_ = 0;
  std::optional<MenuCue> pending_;
  std::future<std::uint32_t> opening_;
  bool playing_ = false;
};

}  // namespace gb::platform
