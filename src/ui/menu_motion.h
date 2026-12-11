#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "render/surface_240.h"
#include "render/theme.h"

namespace gb::ui {

void FadeOut(render::Surface240& surface,
             const std::function<void(const render::Surface240&)>& present);

// One interruptible animation. A second press always acts on the current
// selection and replaces the animation, even mid-transition.
class MenuMotion {
 public:
  enum class Effect { Focus, Forward, Back, Left, Right, Up, Down };

  void Start(Effect effect, int previous_index, std::uint64_t now,
             const render::Surface240& displayed);
  void Stop();
  int WaitMs(std::uint64_t now, int idle_wait) const;
  render::Theme Frame(const render::Theme& theme, std::uint64_t now);
  void Composite(render::Surface240& surface) const;

 private:
  std::vector<std::uint16_t> previous_;
  Effect effect_ = Effect::Focus;
  int previous_index_ = -1;
  std::uint64_t started_ = 0;
  std::uint64_t next_frame_ = 0;
  int elapsed_ = 0;
  bool active_ = false;
};

}  // namespace gb::ui
