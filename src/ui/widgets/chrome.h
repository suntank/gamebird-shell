#pragma once

#include <algorithm>
#include <string>
#include <string_view>

#include "render/theme.h"
#include "ui/widgets/text.h"

namespace gb::ui::widgets {

inline std::string FitLabel(std::string_view text, int width, int scale = 1) {
  const int count = std::max(0, width / (6 * std::max(1, scale)));
  if (static_cast<int>(text.size()) <= count) return std::string(text);
  if (count <= 3) return std::string(text.substr(0, count));
  return std::string(text.substr(0, count - 3)) + "...";
}

inline void DrawContentText(render::Surface240& surface, int x, int y,
                            std::string_view text, std::uint16_t color,
                            int scale = 1) {
  DrawText(surface, x, y, FitLabel(text, 224 - x, scale), color, scale);
}

void DrawMenuFrame(render::Surface240& surface, const render::Theme& theme,
                   std::string_view title);
void DrawMenuFooter(render::Surface240& surface, const render::Theme& theme,
                    std::string_view controls);
void DrawProgress(render::Surface240& surface, const render::Theme& theme,
                  int y, int percent, bool finished = false);
void DrawSparkle(render::Surface240& surface, int x, int y, int radius,
                 std::uint16_t color);
void DrawBird(render::Surface240& surface, render::Rect bounds);
void DrawSelection(render::Surface240& surface, const render::Theme& theme,
                   render::Rect bounds);
struct ListWindow {
  int first;
  int rows;
  int shift;
  int highlight;
  float scroll;
};
ListWindow ScrollingList(const render::Theme& theme, int current, int count,
                         int visible, int step, int anchor);

}  // namespace gb::ui::widgets
