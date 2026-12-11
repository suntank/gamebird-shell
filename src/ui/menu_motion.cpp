#include "ui/menu_motion.h"

#include <algorithm>
#include <cmath>

#include "core/time.h"

namespace gb::ui {
namespace {
constexpr int kFrameMs = 25;
constexpr int kSlideMs = 150;
constexpr int kGlintMs = 225;
}  // namespace

void FadeOut(render::Surface240& surface,
             const std::function<void(const render::Surface240&)>& present) {
  // Only used once a launch has been committed. Skip late frames on slow
  // outputs instead of adding a fixed delay for each framebuffer write.
  constexpr int duration = 125;
  const auto start = core::NowMs();
  const auto* pixels = surface.Pixels();
  const std::vector<std::uint16_t> source(pixels, pixels + surface.Width() * surface.Height());
  for (int frame = kFrameMs; frame <= duration; frame += kFrameMs) {
    const auto now = core::NowMs();
    if (now >= start + frame + kFrameMs) continue;
    if (now < start + frame) core::SleepMs(start + frame - now);
    if (frame == duration) break;
    const int amount = 256 * frame / duration;
    for (std::size_t i = 0; i < source.size(); ++i)
      surface.Pixels()[i] = render::Mix565(source[i], 0, amount);
    present(surface);
  }
}

void MenuMotion::Start(Effect effect, int previous_index, std::uint64_t now,
                       const render::Surface240& displayed) {
  effect_ = effect;
  previous_index_ = previous_index;
  started_ = next_frame_ = now;
  active_ = true;
  if (effect != Effect::Focus) {
    previous_.assign(displayed.Pixels(), displayed.Pixels() + displayed.Width() * displayed.Height());
  }
}

void MenuMotion::Stop() {
  active_ = false;
}

int MenuMotion::WaitMs(std::uint64_t now, int idle_wait) const {
  if (!active_) return idle_wait;
  if (now >= next_frame_) return 0;
  return std::min(idle_wait, static_cast<int>(next_frame_ - now));
}

render::Theme MenuMotion::Frame(const render::Theme& theme, std::uint64_t now) {
  if (!active_) return theme;
  elapsed_ = static_cast<int>(std::min<std::uint64_t>(now - started_, kGlintMs));
  if (elapsed_ == kGlintMs) {
    Stop();
    return theme;
  }
  next_frame_ = std::min(now + kFrameMs, started_ + kGlintMs);
  auto frame = theme;
  frame.glint = static_cast<float>(elapsed_) / kGlintMs;
  if (effect_ == Effect::Focus) {
    frame.previous_index = previous_index_;
    const float remaining = std::max(0.f, 1.f - (elapsed_ + 12) / 115.f);
    frame.travel = remaining * remaining;
  }
  return frame;
}

void MenuMotion::Composite(render::Surface240& surface) const {
  if (!active_ || effect_ == Effect::Focus || elapsed_ >= kSlideMs) return;
  const bool page = effect_ == Effect::Forward || effect_ == Effect::Back;
  const bool vertical = effect_ == Effect::Up || effect_ == Effect::Down;
  const bool reverse = effect_ == Effect::Back || effect_ == Effect::Left || effect_ == Effect::Up;
  const float remaining = 1.f - static_cast<float>(elapsed_) / kSlideMs;
  const int distance = std::lround((page ? 14 : 24) * remaining * remaining) * (reverse ? -1 : 1);
  // Reveal the destination on the very first frame. Leave the header and
  // controls stationary when paging through consoles and game art.
  const int opacity = std::lround(210 * remaining * remaining);
  const int first = page ? 0 : 30;
  const int last = page ? surface.Height() : 208;
  const int width = surface.Width();
  auto* pixels = surface.Pixels();
  // Walk against the shift so the source can be read in place.
  for (int row = first; row < last; ++row) {
    const int y = distance > 0 && vertical ? last - 1 - (row - first) : row;
    const int sy = std::clamp(y - (vertical ? distance : 0), first, last - 1);
    for (int col = 0; col < width; ++col) {
      const int x = distance > 0 && !vertical ? width - 1 - col : col;
      const int sx = std::clamp(x - (vertical ? 0 : distance), 0, width - 1);
      const int i = y * width + x;
      pixels[i] = render::Mix565(pixels[sy * width + sx], previous_[i], opacity);
    }
  }
}

}  // namespace gb::ui
