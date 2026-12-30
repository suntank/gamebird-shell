#include "ui/menu_motion.h"

#include <algorithm>
#include <cmath>

#include "core/time.h"

namespace gb::ui {
namespace {
using Effect = MenuMotion::Effect;
constexpr int kFrameMs = 20;
constexpr int kSlideMs = 200;
constexpr int kGlintMs = 220;
constexpr int kLaunchMs = 240;

float Smooth(float progress) {
  const float t = std::clamp(progress, 0.f, 1.f);
  return t * t * (3 - 2 * t);
}

float Travel(std::uint64_t elapsed) {
  const float remaining = std::max(0.f, 1.f - elapsed / 140.f);
  return remaining * remaining;
}

bool Console(Effect effect) {
  return effect == Effect::ConsoleLeft || effect == Effect::ConsoleRight;
}

bool Transition(Effect effect) {
  return effect == Effect::Forward || effect == Effect::Back ||
         effect == Effect::Left || effect == Effect::Right ||
         effect == Effect::Up || effect == Effect::Down;
}

int Duration(Effect effect) {
  if (effect == Effect::Mascot) return 600;
  if (effect == Effect::Favorite) return 420;
  if (Console(effect)) return 260;
  return kGlintMs;
}
}  // namespace

void DrawLaunchFrame(render::Surface240& surface, const render::Surface240& source,
                     const render::Surface240* cover, int elapsed_ms) {
  const int reveal = std::lround(256 * Smooth(elapsed_ms / 100.f));
  const int fade = std::lround(256 * Smooth(cover ? (elapsed_ms - 100) / 140.f
                                                 : elapsed_ms / float(kLaunchMs)));
  if (cover) {
    const int size = 96 + 2 * std::lround(72 * Smooth(elapsed_ms / 200.f));
    surface.Clear(0);
    surface.BlitScaled(cover->Pixels(), cover->Width(), cover->Height(),
                       (surface.Width() - size) / 2, (surface.Height() - size) / 2, size, size);
  }
  auto* pixels = surface.Pixels();
  const auto* menu = source.Pixels();
  const int count = surface.Width() * surface.Height();
  for (int i = 0; i < count; ++i) {
    const auto color = !cover ? menu[i] :
        reveal < 256 ? render::Mix565(menu[i], pixels[i], reveal) : pixels[i];
    pixels[i] = fade ? render::Mix565(color, 0, fade) : color;
  }
}

void FadeOut(render::Surface240& surface,
             const std::function<void(const render::Surface240&)>& present,
             const render::Surface240* cover) {
  // Launch is committed. Never wait for missed frames or accumulate the
  // presenter's latency. The caller always presents black at hand-off.
  const auto source = surface;
  const auto start = core::NowMs();
  for (int frame = kFrameMs; frame <= kLaunchMs; frame += kFrameMs) {
    const auto now = core::NowMs();
    if (now >= start + frame + kFrameMs) continue;
    if (now < start + frame) core::SleepMs(start + frame - now);
    const auto elapsed = core::NowMs() - start;
    if (elapsed >= kLaunchMs) break;
    DrawLaunchFrame(surface, source, cover, static_cast<int>(elapsed));
    present(surface);
  }
}

void MenuMotion::Start(Effect effect, int previous_index, std::uint64_t now,
                       const render::Surface240& displayed, int target) {
  // Retarget from the last frame the player saw, even if multiple events
  // arrived in one poll. A wrap should never sweep through the whole list.
  const bool continued = active_ && effect_ == Effect::Focus && effect == Effect::Focus &&
                         target_ == previous_index;
  // A stream of presses can arrive on every frame deadline or even faster.
  // Advance the outgoing move if it is due or has never had a chance to move.
  if (continued && (now >= next_frame_ || elapsed_ < kFrameMs))
    cursor_ = target_ + (origin_ - target_) * Travel(now - started_);
  origin_ = continued ? cursor_ : static_cast<float>(previous_index);
  if (previous_index < 0 || std::abs(target - previous_index) > 1) origin_ = target;
  cursor_ = origin_;
  target_ = target;
  effect_ = effect;
  previous_index_ = previous_index;
  started_ = next_frame_ = now;
  elapsed_ = 0;
  active_ = true;
  if (Transition(effect) || Console(effect)) {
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
  const int duration = Duration(effect_);
  elapsed_ = static_cast<int>(std::min<std::uint64_t>(now - started_, duration));
  if (elapsed_ == duration) {
    Stop();
    return theme;
  }
  // Anchor to the beginning of the animation, not the last wake-up.
  next_frame_ = started_ + std::min((elapsed_ / kFrameMs + 1) * kFrameMs, duration);
  auto frame = theme;
  const float progress = static_cast<float>(elapsed_) / duration;
  if (effect_ == Effect::Mascot) {
    frame.mascot = progress;
    return frame;
  }
  frame.glint = std::min(1.f, static_cast<float>(elapsed_) / kGlintMs);
  if (effect_ == Effect::Focus) {
    frame.previous_index = previous_index_;
    frame.travel = Travel(elapsed_);
    if (target_ >= 0) {
      cursor_ = target_ + (origin_ - target_) * frame.travel;
      frame.cursor = cursor_;
    }
  } else if (Console(effect_)) {
    // The last two pixels of overshoot settle gently back at center.
    const float remaining = 1.f - progress;
    const float offset = 40 * remaining * remaining * (1 - 1.9f * progress);
    frame.carousel_x = std::lround(effect_ == Effect::ConsoleLeft ? -offset : offset);
  } else if (effect_ == Effect::Favorite) {
    frame.celebration = progress;
  }
  return frame;
}

void MenuMotion::Composite(render::Surface240& surface) const {
  if (!active_ || (!Transition(effect_) && !Console(effect_))) return;
  const bool page = effect_ == Effect::Forward || effect_ == Effect::Back;
  const bool vertical = effect_ == Effect::Up || effect_ == Effect::Down;
  const bool reverse = effect_ == Effect::Left || effect_ == Effect::Up;
  const int duration = Console(effect_) ? 100 : kSlideMs;
  if (elapsed_ >= duration) return;
  const float remaining = 1.f - Smooth(static_cast<float>(elapsed_) / duration);
  // Reveal the destination on the first frame, even during rapid repeats.
  const int opacity = std::lround((page ? 244 : 224) * remaining);
  const int width = surface.Width();
  auto* pixels = surface.Pixels();
  // Keep the wallpaper registered during page fades. Consoles move their
  // own artwork, so only the content between the fixed bars dissolves.
  const int first = page ? 0 : 30;
  const int last = page ? surface.Height() : 208;
  if (page || Console(effect_)) {
    for (int i = first * width; i < last * width; ++i) {
      if (pixels[i] != previous_[i]) pixels[i] = render::Mix565(pixels[i], previous_[i], opacity);
    }
    return;
  }

  const int distance = std::lround(16 * remaining) * (reverse ? -1 : 1);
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
