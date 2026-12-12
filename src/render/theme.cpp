#include "render/theme.h"

#include "render/surface_240.h"
#include "render/assets.h"
#include "render/image_cache.h"
#include "render/wallpaper.h"

namespace gb::render {

Theme DefaultTheme() {
  return Theme{
      .bg = Rgb565(6, 24, 54),
      .panel = Rgb565(10, 47, 87),
      .panel_border = Rgb565(32, 116, 176),
      .accent = Rgb565(73, 222, 255),
      .text = Rgb565(255, 255, 255),
      .text_dim = Rgb565(180, 219, 249),
      .success = Rgb565(108, 246, 179),
      .gold = Rgb565(255, 209, 72),
  };
}

void DrawThemeBackground(Surface240& surface, const Theme& theme) {
  // Validate the packed image once. If a theme is replaced while the shell
  // is running, use the normal version-aware decoder for subsequent frames.
  const auto png = BundledAsset("ui/systemback.png");
  std::error_code ec;
  const auto modified = std::filesystem::last_write_time(png, ec);
  static const auto initial_path = png;
  static const auto initial_time = modified;
  static Wallpaper pixels;
  static bool packed = !ec && ReadWallpaper(png, pixels);
  if (packed && (ec || png != initial_path || modified != initial_time)) packed = false;
  if (packed) {
    surface.BlitScaled(pixels.data(), kSurfaceWidth, kSurfaceHeight,
                       0, 0, surface.Width(), surface.Height());
    return;
  }
  static ImageCache images(1);
  std::string error;
  if (const auto* background = images.LoadPng(png.string(), error)) {
    surface.BlitScaled(background->pixels.data(), background->width, background->height,
                       0, 0, surface.Width(), surface.Height());
  } else {
    surface.Clear(theme.bg);
  }
}

}  // namespace gb::render
