#pragma once

#include <cstdint>

namespace gb::render {

class Surface240;

struct Theme {
  std::uint16_t bg;
  std::uint16_t panel;
  std::uint16_t panel_border;
  std::uint16_t accent;
  std::uint16_t text;
  std::uint16_t text_dim;
  std::uint16_t success;
  std::uint16_t gold;
  // Defaults produce a settled frame for previews and reduced motion.
  float glint = 1.f;
  float travel = 0.f;
  int previous_index = -1;
  float cursor = -1.f;
  int carousel_x = 0;
  float mascot = 0.f;
  float celebration = 0.f;
};

Theme DefaultTheme();
void DrawThemeBackground(Surface240& surface, const Theme& theme);

}  // namespace gb::render
