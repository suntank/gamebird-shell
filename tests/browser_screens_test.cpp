#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#include <png.h>
#include <unistd.h>

#include "render/surface_240.h"
#include "render/theme.h"
#include "render/assets.h"
#include "render/image_cache.h"
#include "ui/screens/home.h"
#include "ui/widgets/list.h"
#include "ui/widgets/chrome.h"

namespace {

int failures = 0;

void Expect(const bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
  }
}

bool WriteCover(const std::filesystem::path& path) {
  FILE* file = std::fopen(path.c_str(), "wb");
  if (file == nullptr) {
    return false;
  }
  png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr,
                                             nullptr);
  png_infop info = png == nullptr ? nullptr : png_create_info_struct(png);
  if (png == nullptr || info == nullptr || setjmp(png_jmpbuf(png)) != 0) {
    if (png != nullptr) {
      png_destroy_write_struct(&png, info == nullptr ? nullptr : &info);
    }
    std::fclose(file);
    return false;
  }
  png_init_io(png, file);
  png_set_IHDR(png, info, 2, 3, 8, PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE,
               PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
  png_write_info(png, info);
  png_byte row[] = {240, 48, 48, 255, 240, 48, 48, 255};
  png_bytep rows[] = {row, row, row};
  png_write_image(png, rows);
  png_write_end(png, nullptr);
  png_destroy_write_struct(&png, &info);
  std::fclose(file);
  return true;
}

}  // namespace

int main() {
  const auto temp = std::filesystem::temp_directory_path() /
                    ("gamebird-browser-screens-" + std::to_string(::getpid()) + "-" +
                     std::to_string(std::chrono::steady_clock::now()
                                        .time_since_epoch()
                                        .count()));
  std::filesystem::create_directories(temp);
  const auto cover = temp / "cover.png";
  Expect(WriteCover(cover), "write cover fixture");

  const auto theme = gb::render::DefaultTheme();
  gb::render::Surface240 surface;
  {
    gb::render::ImageCache images;
    std::string error;
    const auto* original = images.LoadPng("assets/ui/Tweetrix.png", error);
    Expect(original && original->width == 35 && original->height == 28 &&
               !original->alpha.empty(), "original transparent Tweetrix sprite loads");
    // A different icon in a theme must never change the shell mascot.
    const auto cwd = std::filesystem::current_path();
    std::filesystem::create_directories(temp / "assets/system-art");
    std::filesystem::copy_file(cover, temp / "assets/system-art/apps-icon.png");
    std::filesystem::current_path(temp);
    surface.Clear(theme.bg);
    gb::ui::widgets::DrawBird(surface, {0, 0, 35, 28});
    std::filesystem::current_path(cwd);
    if (original) {
      gb::render::Surface240 expected;
      expected.Clear(theme.bg);
      gb::render::BlitImageFit(expected, *original, {0, 0, 35, 28}, std::nullopt);
      Expect(std::equal(surface.Pixels(), surface.Pixels() + 240 * 240, expected.Pixels()),
             "built-in Tweetrix matches the source pixels and transparency");
    }
  }
  gb::ui::screens::DrawSystems(
      surface, theme,
      {{.name = "Super Nintendo", .game_count = 3, .icon_path = "", .logo_path = ""},
       {.name = "Game Boy", .game_count = 5, .icon_path = "", .logo_path = ""}},
      0, "");
  Expect(surface.Pixels()[81 * 240 + 93] == theme.panel_border &&
             surface.Pixels()[81 * 240 + 138] == theme.accent &&
             surface.Pixels()[81 * 240 + 156] == theme.gold,
         "missing system icon draws the gamepad D-pad and action buttons");

  gb::render::ImageCache wallpaper(1);
  std::string image_error;
  const auto* background = wallpaper.LoadPng(
      gb::render::BundledAsset("ui/systemback.png").string(), image_error);
  Expect(background && image_error.empty(), "bundled systemback wallpaper loads");
  gb::render::Surface240 backdrop;
  gb::render::DrawThemeBackground(backdrop, theme);
  gb::ui::screens::DrawSystems(surface, theme,
      {{"Super Nintendo", 3,
        gb::render::BundledSystemArt("snes-icon.png").string(),
        gb::render::BundledSystemArt("snes-logo.png").string()}}, 0, "");
  Expect(surface.Pixels()[36 * 240 + 68] == backdrop.Pixels()[36 * 240 + 68] &&
             surface.Pixels()[140 * 240 + 28] == backdrop.Pixels()[140 * 240 + 28],
         "console and logo letterboxing retain the full-screen wallpaper");
  Expect(background && surface.Pixels()[0] == background->pixels[0] &&
             surface.Pixels()[239 * 240 + 239] == background->pixels.back(),
         "systemback fills the entire screen including its corners");

  gb::ui::screens::DrawGameBrowser(
      surface, theme, "Super Nintendo",
      {"Chrono Trigger", "Super Metroid", "Zelda"}, 1, cover.string(), "");
  Expect(surface.Pixels()[100 * 240 + 120] == gb::render::Rgb565(240, 48, 48),
         "cover art occupies the browser artwork area");
  Expect(surface.Pixels()[182 * 240 + 16] == theme.accent,
         "selected game row is highlighted");

  surface.Clear(theme.bg);
  gb::ui::widgets::DrawList(surface, 16, 40, 208, 48, 24,
                            {std::string(100, 'W'), "Second", "Third"}, 0, theme);
  bool margin_clean = true;
  for (int y = 40; y < 64; ++y) {
    for (int x = 224; x < 227; ++x) {
      margin_clean &= surface.Pixels()[y * 240 + x] == theme.bg;
    }
  }
  Expect(margin_clean, "long list labels stay inside their row");
  Expect(surface.Pixels()[40 * 240 + 227] == theme.accent,
         "overflowing list displays scroll thumb");
  surface.Clear(theme.bg);
  gb::ui::widgets::DrawList(surface, 16, 40, 208, 48, 0, {"Invalid"}, 0, theme);
  Expect(surface.Pixels()[40 * 240 + 16] == theme.bg,
         "zero-height rows do not draw or divide by zero");
  Expect(gb::ui::widgets::FitLabel("Long title", 36) == "Lon...",
         "bounded labels reserve room for ellipsis");

  std::error_code ec;
  std::filesystem::remove_all(temp, ec);
  if (failures != 0) {
    std::cerr << failures << " browser screen assertion(s) failed\n";
    return 1;
  }
  std::cout << "browser screen tests passed\n";
  return 0;
}
