#include "ui/screens/home.h"

#include <array>
#include <vector>

#include "ui/widgets/list.h"
#include "ui/widgets/chrome.h"

namespace gb::ui::screens {
namespace {

// The masks follow HomeItem order. Each row is eleven pixels wide.
constexpr std::array<std::array<int, 11>, kHomeItemCount> kIcons{{
    {0x020,0x070,0x050,0x0d8,0x088,0x088,0x4a9,0x63b,0x3fe,0x1fc,0x0f8}, // nest
    {0x000,0x180,0x1c0,0x1f0,0x1fc,0x1fe,0x1fc,0x1f0,0x1c0,0x180,0x000}, // play
    {0x000,0x000,0x3fe,0x401,0x505,0x789,0x501,0x471,0x38e,0x000,0x000}, // pad
    {0x0f8,0x104,0x222,0x421,0x421,0x431,0x409,0x401,0x202,0x104,0x0f8}, // clock
    {0x020,0x070,0x070,0x7ff,0x3fe,0x1fc,0x1fc,0x1fc,0x38e,0x302,0x000}, // star
    {0x00c,0x018,0x019,0x01f,0x03e,0x070,0x0e0,0x1c0,0x380,0x300,0x000}, // wrench
    {0x070,0x272,0x3fe,0x1dc,0x78f,0x78f,0x78f,0x1dc,0x3fe,0x272,0x070}, // gear
}};

}  // namespace

void DrawHome(render::Surface240& surface,
              const ui::UIState& state,
              const render::Theme& theme) {
  const std::vector<std::string> items = {
      "Game Bird Nest", state.continue_available ? "Continue playing" : "No recent game",
      "Browse games", "Recent",
      "Favorites", "Tools", "Settings",
  };
  widgets::DrawMenuFrame(surface, theme, "GAME BIRD");
  if (state.continue_available) {
    widgets::DrawText(surface, 16, 38, "LAST", theme.gold);
    widgets::DrawContentText(surface, 50, 38, state.continue_title, theme.text);
  } else {
    widgets::DrawContentText(surface, 16, 38, state.home_selected == HomeIndex(HomeItem::Continue)
        ? "Play a game to continue here" : "Your next game starts here", theme.text_dim);
  }
  widgets::DrawList(surface, 16, 52, 208, 147, 21, items, state.home_selected, theme, widgets::ListStyle::Home);
  for (int i = 0; i < kHomeItemCount; ++i) {
    const auto ink = i == state.home_selected ? theme.gold :
                     i == HomeIndex(HomeItem::Continue) && !state.continue_available ?
                     theme.panel_border : theme.accent;
    for (int y = 0; y < 11; ++y)
      for (int x = 0; x < 11; ++x)
        if (kIcons[i][y] & (1 << (10 - x))) surface.FillRect(24 + x, 56 + i * 21 + y, 1, 1, ink);
  }
  widgets::DrawMenuFooter(surface, theme, "A:OPEN  B:BACK  START:BACK");
}

}  // namespace gb::ui::screens
