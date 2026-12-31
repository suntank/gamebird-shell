#include "ui/screens/home.h"

#include <algorithm>

#include "render/image_cache.h"
#include "ui/widgets/list.h"
#include "ui/widgets/text.h"
#include "ui/widgets/chrome.h"

namespace gb::ui::screens {
namespace {

std::string FitText(std::string text, const std::size_t max_chars) {
  if (text.size() <= max_chars) {
    return text;
  }
  if (max_chars <= 3) {
    return text.substr(0, max_chars);
  }
  text.resize(max_chars - 3);
  return text + "...";
}

void DrawCenteredText(render::Surface240& surface,
                      const int y,
                      const std::string& text,
                      const std::uint16_t color,
                      const int scale = 1) {
  const int width = widgets::MeasureTextWidth(text, scale);
  widgets::DrawContentText(surface, std::max(0, (surface.Width() - width) / 2), y, text,
                    color, scale);
}

const render::CachedImage* GameArtwork(const std::string& path) {
  static render::ImageCache cache(10);
  std::string error;
  return cache.LoadImage(path, error);
}

void DrawCartridge(render::Surface240& surface, const render::Theme& theme) {
  // Give games without scraped artwork a Game Bird cartridge.
  surface.FillRect(81, 49, 80, 102, theme.bg);
  surface.FillRect(77, 46, 86, 99, theme.panel_border);
  surface.FillRect(80, 43, 80, 104, theme.panel_border);
  surface.FillRect(81, 46, 78, 96, theme.panel);
  surface.FillRect(86, 60, 68, 61, theme.bg);
  surface.StrokeRect(86, 60, 68, 61, theme.accent);
  widgets::DrawBird(surface, {103, 71, 35, 28});
  DrawCenteredText(surface, 109, "GAME BIRD", theme.gold);
  for (int i = 0; i < 3; ++i)
    surface.FillRect(97, 126 + 4 * i, 46, 2, theme.panel_border);
  widgets::DrawSparkle(surface, 176, 67, 3, theme.gold);
  widgets::DrawSparkle(surface, 65, 126, 2, theme.accent);
}

}  // namespace

void DrawLaunchCover(render::Surface240& cover, const render::Theme& theme,
                     const std::string& box_art_path) {
  cover.Clear(0);
  if (const auto* artwork = GameArtwork(box_art_path)) {
    render::BlitImageFit(cover, *artwork, {0, 0, 240, 240}, std::nullopt);
  } else {
    render::Surface240 cartridge;
    cartridge.Clear(0);
    DrawCartridge(cartridge, theme);
    cover.BlitScaled(cartridge.Pixels(), 240, 240, -120, -78, 480, 480);
  }
}

void DrawGameList(render::Surface240& surface,
                  const render::Theme& theme,
                  const std::string& title,
                  const std::vector<std::string>& games,
                  const int selected,
                  const std::string& status) {
  widgets::DrawMenuFrame(surface, theme, title);
  widgets::DrawList(surface, 16, 40, 208, 150, 24, games, selected, theme);
  if (games.empty()) {
    widgets::DrawContentText(surface, 16, 80, "NO GAMES FOUND", theme.text_dim, 1);
  }
  if (!status.empty()) {
    widgets::DrawContentText(surface, 16, 196, status, theme.text_dim, 1);
  }
  widgets::DrawMenuFooter(surface, theme, "A:OPEN  B:BACK  START:MENU");
}

void DrawGameBrowser(render::Surface240& surface,
                     const render::Theme& theme,
                     const std::string& system_name,
                     const std::vector<std::string>& games,
                     const int selected,
                     const std::string& box_art_path,
                     const std::string& status) {
  widgets::DrawMenuFrame(surface, theme, system_name);

  constexpr render::Rect art_bounds{16, 34, 208, 130};
  if (const auto* artwork = GameArtwork(box_art_path)) {
    render::BlitImageFit(surface, *artwork, art_bounds, theme.bg);
  } else {
    DrawCartridge(surface, theme);
  }

  widgets::DrawMenuFooter(surface, theme, "A:OPEN  B:BACK  START:MENU");
  if (games.empty()) {
    DrawCenteredText(surface, 185, "NO GAMES FOUND", theme.text_dim);
    if (!status.empty()) DrawCenteredText(surface, 199, FitText(status, 34), theme.gold);
    return;
  }

  const int current = std::clamp(selected, 0, static_cast<int>(games.size()) - 1);
  const int previous =
      (current + static_cast<int>(games.size()) - 1) % games.size();
  const int next = (current + 1) % games.size();
  if (games.size() > 1)
    DrawCenteredText(surface, 167, FitText(games[previous], 34), theme.text_dim);
  widgets::DrawSelection(surface, theme, {16, 177, 208, 19});
  const auto& label = games[current];
  const int width = widgets::MeasureReadableTextWidth(label);
  if (width <= 196) widgets::DrawReadableText(surface, (240 - width) / 2, 181, label, theme.text);
  else DrawCenteredText(surface, 183, FitText(label, 32), theme.text);
  // Reserve this line for Down's destination, including two-game wrap.
  if (games.size() > 1)
    DrawCenteredText(surface, 199, FitText(games[next], 34), theme.text_dim);
}

}  // namespace gb::ui::screens
