#include "ui/widgets/chrome.h"

#include <array>
#include <cmath>

#include "render/assets.h"
#include "render/image_cache.h"

namespace gb::ui::widgets {

using render::Mix565;
using render::Rgb565;

void DrawSparkle(render::Surface240& surface, int x, int y, int radius,
                 std::uint16_t color) {
  if (radius <= 0) return;
  surface.FillRect(x - radius, y, radius * 2 + 1, 1, color);
  surface.FillRect(x, y - radius, 1, radius * 2 + 1, color);
  if (radius > 2) surface.FillRect(x - 1, y - 1, 3, 3, color);
  surface.FillRect(x, y, 1, 1, Rgb565(255, 255, 255));
}

void DrawBird(render::Surface240& surface, render::Rect bounds) {
  static render::ImageCache images(1);
  std::string error;
  if (const auto* bird = images.LoadPng(render::BundledSystemArt("apps-icon.png").string(), error))
    render::BlitImageFit(surface, *bird, bounds, std::nullopt, true);
}

void DrawMenuFrame(render::Surface240& surface, const render::Theme& theme,
                   std::string_view title) {
  render::DrawThemeBackground(surface, theme);
  if (title.size() <= 14) {
    DrawText(surface, 16, 10, title, theme.bg, 2);
    DrawText(surface, 16, 8, title, theme.text, 2);
  } else if (title.size() <= 19) {
    DrawReadableText(surface, 16, 11, title, theme.text);
  } else {
    DrawText(surface, 16, 13, FitLabel(title, 204), theme.text);
  }
  if (title.size() <= 19) {
    const int hop = std::lround(12 * theme.glint * (1 - theme.glint));
    DrawBird(surface, {197, 4 - hop, 27, 22});
    DrawSparkle(surface, 192, 14, 2 + hop / 2, theme.gold);
  }
  surface.FillRect(16, 28, 208, 1, theme.panel_border);
  surface.FillRect(16, 28, 32, 1, theme.accent);
}

void DrawMenuFooter(render::Surface240& surface, const render::Theme& theme,
                    std::string_view controls) {
  surface.FillRect(16, 208, 208, 1, theme.panel_border);
  // Short control hints get individual keycaps. Keep the two-line layout
  // available for verbose instructions, status messages and Bluetooth tabs.
  struct Hint { std::string_view key, label; };
  std::array<Hint, 5> hints{};
  int count = 0, width = 0;
  auto rest = controls;
  while (!rest.empty() && count < static_cast<int>(hints.size())) {
    const auto token = rest.substr(0, rest.find(' '));
    const auto colon = token.find(':');
    if (colon == std::string_view::npos || !colon || colon + 1 >= token.size()) break;
    hints[count++] = {token.substr(0, colon), token.substr(colon + 1)};
    width += MeasureTextWidth(token) + 5;
    rest.remove_prefix(token.size());
    while (!rest.empty() && rest.front() == ' ') rest.remove_prefix(1);
  }
  if (count && rest.empty() && width + 5 * (count - 1) <= 208) {
    const int gap = count > 1 ? std::min(17, (208 - width) / (count - 1)) : 0;
    int x = (240 - width - gap * (count - 1)) / 2;
    for (int i = 0; i < count; ++i) {
      const auto [key, label] = hints[i];
      const auto color = key == "A" ? theme.success : key == "B" ? Rgb565(255, 145, 138) :
                         key == "X" ? theme.accent : key == "Y" ? theme.gold : theme.text_dim;
      const int w = MeasureTextWidth(key) + 7;
      surface.FillRect(x + 2, 217, w - 4, 14, Mix565(theme.bg, color, 115));
      surface.FillRect(x + 2, 216, w - 4, 13, color);
      surface.FillRect(x, 218, w, 9, color);
      DrawText(surface, x + 4, 219, key, theme.bg);
      DrawText(surface, x + w + 4, 219, label, theme.text);
      x += w + 4 + MeasureTextWidth(label) + gap;
    }
  } else if (controls.size() <= 34) {
    DrawText(surface, (240 - MeasureTextWidth(controls)) / 2, 219, controls, theme.text_dim);
  } else {
    auto split = controls.rfind(' ', 34);
    if (split == std::string_view::npos) split = 34;
    DrawText(surface, 16, 212, controls.substr(0, split), theme.text_dim);
    const auto next = split + (controls[split] == ' ' ? 1 : 0);
    DrawText(surface, 16, 224, FitLabel(controls.substr(next), 208), theme.text_dim);
  }
}

void DrawProgress(render::Surface240& surface, const render::Theme& theme,
                  int y, int percent, bool finished) {
  surface.FillRect(16, y, 208, 12, theme.bg);
  surface.StrokeRect(16, y, 208, 12, theme.panel_border);
  const int width = 204 * std::clamp(percent, 0, 100) / 100;
  const auto color = finished ? theme.success : theme.accent;
  surface.FillRect(18, y + 2, width, 8, color);
  surface.FillRect(18, y + 2, width, 2, Mix565(color, theme.text, 120));
  for (int x = 10; x < width; x += 10) surface.FillRect(18 + x, y + 2, 1, 8, theme.bg);
}

int SelectionOffset(const render::Theme& theme, int current, int first, int step) {
  // Wraps and scrolling windows already move the contents under the cursor.
  if (theme.previous_index < first || std::abs(theme.previous_index - current) != 1) return 0;
  return std::lround((theme.previous_index - current) * step * theme.travel);
}

void DrawSelection(render::Surface240& surface, const render::Theme& theme,
                   render::Rect bounds) {
  const auto [x, y, w, h] = bounds;
  const int shine = std::lround((w + 52) * theme.glint) - 26;
  const int flash = std::lround(58 * (1 - theme.glint));
  const auto top = Mix565(Rgb565(12, 110, 193), theme.accent, flash);
  const auto bottom = Rgb565(16, 56, 138);
  for (int row = 1; row < h - 1; ++row) {
    const auto base = Mix565(top, bottom, 256 * row / h);
    surface.FillRect(x, y + row, w, 1, base);
    if (theme.glint < 1.f) {
      const int edge = shine + (h / 2 - row) / 2;
      const int left = std::clamp(edge - 14, 0, w);
      const int right = std::clamp(edge + 10, 0, w);
      surface.FillRect(x + left, y + row, right - left, 1, Mix565(base, theme.accent, 56));
    }
  }
  surface.FillRect(x, y, w - 2, 1, Mix565(theme.accent, theme.text, flash * 3));
  surface.FillRect(x, y + h - 1, w - 2, 1, Rgb565(43, 152, 224));
  surface.FillRect(x, y, 3, h, theme.accent);
  surface.FillRect(x + w - 1, y + 2, 1, h - 4, theme.panel_border);
}

}  // namespace gb::ui::widgets
