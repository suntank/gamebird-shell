#include "ui/screens/home.h"

#include <algorithm>
#include <cmath>

#include "render/image_cache.h"
#include "ui/widgets/text.h"
#include "ui/widgets/chrome.h"

namespace gb::ui::screens {
namespace {

// Long names share a prefix in the two twelve-character navigation slots.
// Keep the selected system's full name in the center.
std::string NeighborLabel(const std::string& name) {
  if (name == "Game Boy Color") return "GBC";
  if (name == "Game Boy Advance") return "GBA";
  if (name == "Super Nintendo") return "SNES";
  if (name == "Sony PlayStation") return "PlayStation";
  return name.size() > 12 ? name.substr(0, 9) + "..." : name;
}

void DrawCenteredText(render::Surface240& surface,
                      const int y,
                      const std::string& text,
                      const std::uint16_t color,
                      const int scale = 1,
                      const int offset = 0) {
  const auto label = widgets::FitLabel(text, surface.Width() - 32, scale);
  const int center = (surface.Width() - widgets::MeasureTextWidth(label, scale)) / 2;
  const int room = center - 16;
  widgets::DrawText(surface, center + std::clamp(offset, -room, room), y, label, color, scale);
}

void DrawConsoleGlow(render::Surface240& surface, const render::Theme& theme,
                     const int offset) {
  // A soft backlight keeps dark controllers readable against the wallpaper.
  // The frame already dirtied this area, including the entire 30px slide.
  const int strength = 96 + std::lround(56 * (1.f - theme.glint));
  constexpr int radius = 64;
  for (int y = -52; y <= 52; ++y) {
    auto* row = surface.Pixels() + (84 + y) * surface.Width() + 120 + offset;
    const int span = radius * radius - y * y * 3 / 2;
    for (int x = -radius; x <= radius; ++x) {
      const int weight = span - x * x;
      if (weight > 0) {
        row[x] = render::Mix565(row[x], theme.accent, strength * weight / (radius * radius));
      }
    }
  }
}

void DrawFallbackConsole(render::Surface240& surface,
                         const render::Theme& theme, int offset, std::string_view path) {
  using render::Rgb565;
  const int x = 120 + offset;
  constexpr auto ink = Rgb565(10, 17, 44);
  constexpr auto silver = Rgb565(195, 206, 238);
  constexpr auto shade = Rgb565(103, 120, 172);
  constexpr auto violet = Rgb565(103, 83, 216);
  const auto box = [&](int dx, int y, int w, int h, std::uint16_t color) {
    surface.FillRect(x + dx, y, w, h, color);
  };
  const auto disk = [&](int dx, int y, int r, std::uint16_t color) {
    int half = r;
    for (int row = 0; row <= r; ++row) {
      while (half * half + row * row > r * r) --half;
      box(dx - half, y + row, half * 2 + 1, 1, color);
      if (row) box(dx - half, y - row, half * 2 + 1, 1, color);
    }
  };
  box(-34, 126, 68, 2, theme.panel);
  box(-24, 125, 48, 4, theme.bg);
  if (path.ends_with("apps-icon.png")) {
    widgets::DrawBird(surface, {x - 52, 39, 105, 84});
    widgets::DrawSparkle(surface, x - 36, 56, 4, theme.gold);
    widgets::DrawSparkle(surface, x + 37, 103, 3, theme.accent);
  } else if (path.ends_with("gb-icon.png") || path.ends_with("gbc-icon.png") ||
             path.ends_with("gba-icon.png")) {
    const bool wide = path.ends_with("gba-icon.png");
    const bool mono = path.ends_with("gb-icon.png");
    const int w = wide ? 49 : 31, h = wide ? 32 : 43;
    const auto body = mono ? silver : wide ? violet : theme.accent;
    box(-w, 82 - h, w * 2, h * 2, ink);
    box(3 - w, 85 - h, w * 2 - 6, h * 2 - 6, body);
    box(4 - w, 86 - h, w * 2 - 8, 2, theme.text);
    const int y = wide ? 62 : 49;
    box(-24, y, 48, 42, ink);
    box(-19, y + 4, 38, 33, mono ? Rgb565(175, 195, 112) : theme.panel);
    for (int i = 0; i < 9; ++i) {
      box(-15 + i, y + 13 + i, 3, 3, mono ? ink : theme.success);
      box(10 - i, y + 13 + i, 3, 3, mono ? ink : theme.success);
    }
    const int dx = wide ? 35 : 15, dy = wide ? 82 : 104;
    box(-dx - 8, dy - 2, 17, 5, ink);
    box(-dx - 2, dy - 8, 5, 17, ink);
    for (int sign : {-1, 1}) {
      disk(dx + sign * 5, dy - sign * 3, 5, ink);
      disk(dx + sign * 5, dy - sign * 3, 3, mono ? violet : theme.gold);
      box(sign * 5 - 3, 113 - (wide ? 7 : 0), 7, 3, ink);
    }
  } else if (path.ends_with("genesis-icon.png") || path.ends_with("nes-icon.png")) {
    const bool six = path.ends_with("genesis-icon.png");
    if (six) {
      for (int side : {-1, 1}) {
        disk(side * 31, 93, 20, ink);
        disk(side * 31, 93, 17, theme.panel_border);
      }
    }
    box(-48, 60, 96, 44, ink);
    box(-45, 63, 90, 38, six ? theme.panel_border : silver);
    box(-42, 66, 84, 32, theme.panel);
    box(-38, 80, 21, 6, theme.text);
    box(-31, 73, 7, 20, theme.text);
    box(-8, 84, 7, 3, shade);
    if (!six) box(2, 84, 7, 3, shade);
    for (int i = 0; i < (six ? 3 : 2); ++i) {
      disk(34 - i * 11, 85 + (six ? 4 - 2 * i : 0), 5, six ? theme.accent : theme.gold);
      if (six) disk(34 - i * 11, 77 - 2 * i, 4, silver);
    }
  } else if (path.ends_with("psx-icon.png")) {
    // Optical disc with two opposing bands of prismatic reflection.
    disk(0, 84, 41, ink);
    disk(0, 82, 39, shade);
    disk(0, 81, 38, theme.text);
    disk(0, 81, 36, silver);
    for (int y = 0; y < 35; ++y) {
      for (int dx = y / 2; dx < y * 2 && dx * dx + y * y <= 35 * 35; ++dx) {
        const auto color = dx < y ? theme.accent : dx < y * 3 / 2 ? theme.text : theme.success;
        box(dx, 81 + y, 1, 1, color);
        box(-dx, 81 - y, 1, 1, color);
      }
    }
    disk(0, 81, 15, shade);
    disk(0, 81, 13, theme.text);
    disk(0, 81, 10, silver);
    disk(0, 81, 7, ink);
    widgets::DrawSparkle(surface, x + 30, 58, 5, theme.text);
  } else if (path.ends_with("n64-icon.png")) {
    // A stepped cartridge with a tiny mountain landscape on the label.
    box(-46, 59, 92, 58, ink);
    box(-39, 51, 78, 14, ink);
    box(-31, 47, 62, 10, ink);
    box(-43, 62, 86, 52, shade);
    box(-36, 54, 72, 50, silver);
    box(-28, 50, 56, 6, theme.text);
    box(-42, 62, 84, 43, silver);
    for (int side : {-1, 1}) {
      box(side * 35 - 3, 65, 7, 36, shade);
      box(side * 35 - 3, 65, 2, 36, theme.text);
    }
    box(-28, 60, 56, 43, ink);
    box(-25, 63, 50, 37, violet);
    disk(10, 74, 7, theme.gold);
    for (int row = 0; row < 23; ++row) {
      box(-10 - row / 2, 77 + row, 2 + row, 1, row < 6 ? theme.text : theme.accent);
      if (row > 7) box(10 - (row - 8), 77 + row, 1 + 2 * (row - 8), 1, theme.success);
    }
    for (int pin = -23; pin < 24; pin += 5) box(pin, 110, 3, 4, theme.gold);
  } else {
    // A two-tone gamepad for SNES and unrecognized systems.
    for (int side : {-1, 1}) disk(side * 27, 85, 26, ink);
    box(-27, 59, 54, 44, ink);
    for (int side : {-1, 1}) disk(side * 27, 85, 23, shade);
    box(-27, 62, 54, 38, silver);
    for (int side : {-1, 1}) {
      disk(side * 27, 82, 22, silver);
      disk(side * 27, 82, 18, shade);
    }
    box(-39, 78, 24, 8, ink);
    box(-31, 70, 8, 24, ink);
    box(-29, 80, 4, 4, theme.panel_border);
    for (int side : {-1, 1}) {
      disk(27 + side * 9, 82, 6, ink);
      disk(27 + side * 9, 81, 5, side < 0 ? theme.accent : theme.gold);
      disk(27, 82 + side * 9, 6, ink);
      disk(27, 81 + side * 9, 5, side < 0 ? violet : theme.success);
      box(side * 4 - 2, 89, 5, 3, ink);
    }
  }
}

}  // namespace

void DrawSystems(render::Surface240& surface,
                 const render::Theme& theme,
                 const std::vector<SystemCarouselItem>& systems,
                 const int selected,
                 const std::string& status) {
  widgets::DrawMenuFrame(surface, theme, "SYSTEMS");

  if (systems.empty()) {
    DrawCenteredText(surface, 102, "NO GAMES INSTALLED", theme.text_dim);
  } else {
    const int current = std::clamp(selected, 0, static_cast<int>(systems.size()) - 1);
    const auto& item = systems[static_cast<std::size_t>(current)];
    // Keep the console clear of the arrows. The logo trails it briefly
    // before following the final bounce, even when the art is missing.
    const int icon_x = std::lround(std::clamp(theme.carousel_x, -40, 40) * .75f);
    const int logo_x = std::clamp(theme.carousel_x / 2, -12, 12);
    DrawConsoleGlow(surface, theme, icon_x);
    static render::ImageCache image_cache(18);  // Icon and logo for each system.
    std::string image_error;
    const auto* icon = image_cache.LoadPng(item.icon_path, image_error);
    if (icon != nullptr) {
      // The extra column lets the 35-pixel Tweetrix icon scale exactly 3x.
      const int width = item.icon_path.ends_with("apps-icon.png") ? 105 : 104;
      render::BlitImageFit(surface, *icon, {68 + icon_x, 36, width, 96}, std::nullopt, true);
    } else {
      DrawFallbackConsole(surface, theme, icon_x, item.icon_path);
    }

    const auto* logo = image_cache.LoadPng(item.logo_path, image_error);
    if (logo != nullptr) {
      render::BlitImageFit(surface, *logo, {28 + logo_x, 140, 184, 28}, std::nullopt, true);
    } else {
      DrawCenteredText(surface, 147, item.name, theme.bg, 2, logo_x);
      DrawCenteredText(surface, 145, item.name, theme.text, 2, logo_x);
    }

    DrawCenteredText(surface, 174,
                     std::to_string(item.game_count) +
                         (item.game_count == 1 ? " GAME" : " GAMES"),
                     theme.text);

    if (systems.size() > 1) {
      const int offset = static_cast<int>((1.f - theme.glint) * 5);
      for (int i = 0; i < 7; ++i) {
        surface.FillRect(26 + i - offset, 81 - i, 3, 3, theme.accent);
        surface.FillRect(26 + i - offset, 81 + i, 3, 3, theme.accent);
        surface.FillRect(211 - i + offset, 81 - i, 3, 3, theme.accent);
        surface.FillRect(211 - i + offset, 81 + i, 3, 3, theme.accent);
      }
      const int dots = std::min(15, static_cast<int>(systems.size()));
      const int first = std::clamp(current - dots / 2, 0, static_cast<int>(systems.size()) - dots);
      for (int i = 0; i < dots; ++i) {
        const bool active = first + i == current;
        const int x = 120 - dots * 5 + i * 10;
        surface.FillRect(x + (active ? 1 : 3), 187, active ? 8 : 4, 3,
                         active ? theme.gold : theme.panel_border);
      }
      widgets::DrawSparkle(surface, 181 + icon_x, 54, offset, theme.gold);
      widgets::DrawSparkle(surface, 57 + icon_x, 114, offset - 1, theme.accent);
      const int previous =
          (current + static_cast<int>(systems.size()) - 1) % systems.size();
      const int next = (current + 1) % systems.size();
      widgets::DrawContentText(surface, 16, 197,
                        "< " + NeighborLabel(systems[previous].name), theme.text_dim, 1);
      const std::string next_text = NeighborLabel(systems[next].name) + " >";
      widgets::DrawContentText(surface,
                        224 - widgets::MeasureTextWidth(next_text), 197, next_text,
                        theme.text_dim, 1);
    }
  }

  if (!status.empty()) {
    widgets::DrawMenuFooter(surface, theme, status);
  } else {
    widgets::DrawMenuFooter(surface, theme, "A:OPEN  B:BACK  START:MENU");
  }
}

}  // namespace gb::ui::screens
