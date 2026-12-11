#include "render/theme.h"

#include "render/surface_240.h"
#include "render/assets.h"
#include "render/image_cache.h"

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
  static ImageCache images(1);
  std::string error;
  if (const auto* background = images.LoadPng(BundledAsset("ui/systemback.png").string(), error)) {
    surface.BlitScaled(background->pixels.data(), background->width, background->height,
                       0, 0, surface.Width(), surface.Height());
  } else {
    surface.Clear(theme.bg);
  }
}

}  // namespace gb::render
