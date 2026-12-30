#include "ui/widgets/list.h"

#include <algorithm>
#include <cmath>

#include "ui/widgets/text.h"
#include "ui/widgets/chrome.h"

namespace gb::ui::widgets {

namespace {
void FavoriteBurst(render::Surface240& surface, const render::Theme& theme, int x, int y) {
  const float t = theme.celebration;
  if (t <= 0.f || t >= 1.f) return;
  constexpr int sparks[][2] = {{-37, -23}, {-13, -31}, {8, -24}, {16, -6},
                               {5, 7}, {-21, 10}, {-33, -5}};
  const float distance = t * (2 - t);
  for (const auto& spark : sparks) {
    const int dx = std::lround(distance * spark[0]);
    const int dy = std::lround(distance * spark[1] + 13 * t * t);
    const int radius = std::lround((1 - t) * (spark[0] % 2 ? 4 : 3));
    DrawSparkle(surface, x + dx, y + dy, radius, theme.gold);
  }
}
}  // namespace

void DrawList(render::Surface240& surface,
              const int x,
              const int y,
              const int w,
              const int h,
              const int item_h,
              const std::vector<std::string>& items,
              const int selected,
              const render::Theme& theme,
              const ListStyle style) {
  if (item_h <= 0 || h < item_h || w <= 20) {
    return;
  }

  const int visible_rows = h / item_h;
  const int current = items.empty() ? -1 : std::clamp(selected, 0, static_cast<int>(items.size()) - 1);
  const int count = static_cast<int>(items.size());
  const auto window = ScrollingList(theme, current, count, visible_rows, item_h, visible_rows - 1);
  const int top = y - window.shift;
  surface.ClipRows(y, y + visible_rows * item_h);
  const int icon_space = style == ListStyle::Home ? 18 : 0;
  const int left = x + 9 + icon_space;
  const int label_width = w - 28 - icon_space;
  for (int row = 0; row < window.rows; ++row) {
    surface.FillRect(x, top + row * item_h, w, item_h - 2, theme.panel);
  }
  if (current >= 0) {
    DrawSelection(surface, theme, {x, y + window.highlight, w, item_h - 2});
  }

  for (int row = 0; row < window.rows; ++row) {
    const int index = window.first + row;
    const bool active = index == current;
    const int center = top + row * item_h + (item_h - 2) / 2;
    const std::string_view label = items[index];
    const bool toggle = style == ListStyle::Options && (label.ends_with(": ON") || label.ends_with(": OFF"));
    const bool enabled = label.ends_with(": ON");
    const auto name = toggle ? label.substr(0, label.rfind(':')) : label;
    const int width = toggle ? label_width - 18 : label_width;
    if (item_h >= 18 && MeasureReadableTextWidth(name) <= width) {
      DrawReadableText(surface, left, center - 5, name, theme.text);
    } else {
      DrawText(surface, left, center - 3, FitLabel(name, width), theme.text);
    }
    if (toggle) {
      const auto color = enabled ? theme.success : theme.text_dim;
      surface.FillRect(x + w - 32, center - 5, 25, 11, theme.bg);
      DrawText(surface, x + w - (enabled ? 25 : 28), center - 3, enabled ? "ON" : "OFF", color);
    } else if (active) {
      const int tip = x + w - 9 + std::lround(theme.travel * 3);
      for (int i = 0; i < 5; ++i)
        surface.FillRect(tip - 4 + i, center - 4 + i, 2, 9 - 2 * i, theme.gold);
    }
  }
  surface.ClipRows();
  if (current >= 0)
    FavoriteBurst(surface, theme, x + w - 14, y + window.highlight + item_h / 2);
  if (count > visible_rows) {
    const int track = visible_rows * item_h - 2;
    const int thumb = std::max(6, track * visible_rows / count);
    const int offset = std::lround((track - thumb) * window.scroll / (count - visible_rows));
    surface.FillRect(x + w + 3, y, 2, track, theme.bg);
    surface.FillRect(x + w + 3, y + offset, 2, thumb, theme.accent);
  }
}

}  // namespace gb::ui::widgets
