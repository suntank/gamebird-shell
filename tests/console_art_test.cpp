// Exercise the shipping scanner, menu routing and 240x240 renderer without a
// device. An optional directory receives only the settled native frames.
#define main gamebird_shell_program_main
#include "../src/main.cpp"
#undef main

#include <png.h>
#include <unistd.h>

#include "render/image_cache.h"

namespace {
namespace fs = std::filesystem;
using gb::render::Surface240;
using gb::platform::Button;
using gb::ui::Screen;

struct Platform {
  const char* id;
  const char* label;
  const char* extension;
};
constexpr Platform platforms[] = {
    {"apps", "GAMEBIRD", ".gbgame"}, {"gb", "Game Boy", ".gb"},
    {"gbc", "Game Boy Color", ".gbc"}, {"gba", "Game Boy Advance", ".gba"},
    {"nes", "NES", ".nes"}, {"snes", "Super Nintendo", ".sfc"},
    {"genesis", "Sega Genesis", ".md"}, {"n64", "Nintendo 64", ".z64"},
    {"psx", "Sony PlayStation", ".chd"},
};

void Check(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error(message);
}

struct Scratch {
  fs::path path;
  Scratch() {
    auto pattern = (fs::temp_directory_path() / "gamebird-cards-XXXXXX").string();
    Check(mkdtemp(pattern.data()) != nullptr, "cannot create disposable library");
    path = pattern;
  }
  ~Scratch() { std::error_code ec; fs::remove_all(path, ec); }
};

void SolidPng(const fs::path& file, const std::array<png_byte, 4>& pixel) {
  png_image info{};
  info.version = PNG_IMAGE_VERSION;
  info.width = info.height = 1;
  info.format = PNG_FORMAT_RGBA;
  Check(png_image_write_to_file(&info, file.c_str(), 0, pixel.data(), 0, nullptr),
        "could not write PNG fixture");
}

void Capture(const fs::path& out, const std::string& id, const Surface240& surface) {
  std::ofstream ppm(out / (id + ".ppm"), std::ios::binary);
  std::ofstream rgb(out / (id + ".rgb565"), std::ios::binary);
  ppm << "P6\n240 240\n255\n";
  for (int i = 0; i < 240 * 240; ++i) {
    const auto p = surface.Pixels()[i];
    rgb.put(static_cast<char>(p));
    rgb.put(static_cast<char>(p >> 8));
    ppm.put(static_cast<char>((p >> 11) * 255 / 31));
    ppm.put(static_cast<char>(((p >> 5) & 63) * 255 / 63));
    ppm.put(static_cast<char>((p & 31) * 255 / 31));
  }
  Check(ppm.flush() && rgb.flush(), "frame write failed");
}

bool Same(const Surface240& a, const Surface240& b) {
  return std::equal(a.Pixels(), a.Pixels() + 240 * 240, b.Pixels());
}
}  // namespace

int main(int argc, char** argv) try {
  Check(argc <= 2, "usage: console_art_test [capture-directory]");
  const fs::path out = argc == 2 ? argv[1] : "";
  std::ofstream report;
  if (!out.empty()) {
    fs::create_directories(out);
    report.open(out / "geometry.tsv");
    report << "id\tname\tsource_w\tsource_h\tleft\ttop\twidth\theight\tvisible_pixels\n";
  }
  Scratch tmp;
  const auto games = tmp.path / "games";
  const auto custom = tmp.path / "system-art";
  const auto blank = tmp.path / "transparent.png";
  fs::create_directories(custom);
  SolidPng(blank, {0, 0, 0, 0});
  for (const auto& sys : platforms) {
    fs::create_directories(games / sys.id);
    std::ofstream(games / sys.id / ("Fixture" + std::string(sys.extension))) << "test marker";
  }

  gb::db::Database db;
  Check(db.Open(":memory:") && db.InitSchema(), "SQLite initialization");
  Args args;
  args.db_path = (tmp.path / "catalog.db").string();
  gb::db::ScanConfig scan;
  scan.systems_dir = args.systems_dir;
  scan.override_roots = {games.string()};
  gb::db::ScanStats stats;
  Check(gb::db::RunIncrementalScan(db, scan, stats) && stats.games_upserted == static_cast<int>(std::size(platforms)),
        "production scan did not discover all nine fixtures");
  LibraryState lib;
  lib.db_ready = true;
  lib.system_artwork_dir = custom.string();
  LoadSystems(db, lib);
  RestoreBrowse(args, db, lib);
  Check(lib.systems.size() == std::size(platforms), "unexpected number of visible systems");
  gb::ui::UIState ui;
  ui.show_diagnostics = false;
  auto press = [&](Button b) { HandleButton(b, ui, lib, db, args); RememberBrowse(lib, ui); };
  press(Button::Down); press(Button::Down); press(Button::A);
  Check(ui.screen == Screen::Systems && lib.systems[lib.system_selected].id == "apps",
        "Browse Games should enter the carousel on GAMEBIRD");
  auto draw = [&](int travel = 0) {
    auto theme = gb::render::DefaultTheme();
    theme.carousel_x = travel;
    Surface240 frame;
    DrawScreen(frame, ui, theme, gb::core::NowMs(), lib);
    return frame;
  };

  const auto art = fs::path("assets/system-art");
  Check(fs::equivalent(art / "apps-icon.png", "assets/ui/Tweetrix.png"), "Apps must use Tweetrix");
  Check(!fs::exists("assets/ui/systemback.png") && !fs::exists("assets/ui/systemback.rgb565"),
        "expected the kit's built-in background");
  std::set<std::string> seen;
  std::set<std::vector<std::uint16_t>> distinct;
  gb::render::ImageCache images(9);
  for (size_t n = 0; n < std::size(platforms); ++n) {
    const int index = lib.system_selected;
    const auto id = lib.systems.at(index).id;
    Check(seen.insert(id).second, "carousel repeated " + id);
    const auto sys = std::find_if(std::begin(platforms), std::end(platforms),
        [&](const auto& entry) { return id == entry.id; });
    Check(sys != std::end(platforms), "unknown system " + id);
    const auto cards = BuildSystemCards(lib);
    const auto& item = cards.at(index);
    Check(item.name == sys->label && item.game_count == 1, id + " label or count");
    const auto icon = art / (id + "-icon.png");
    Check(fs::equivalent(icon, item.icon_path), id + " resolves to the wrong asset");
    Check(!fs::exists(item.logo_path), id + " should use a text label");
    std::string error;
    const auto* image = images.LoadPng(icon.string(), error);
    const bool apps = id == "apps";
    Check(image && !image->alpha.empty() && image->width == (apps ? 35 : 104) &&
          image->height == (apps ? 28 : 96), id + " invalid icon dimensions or transparency");

    // Replace just the icon with a transparent PNG to isolate the shipped
    // background, glow, arrows, lettering and footer at the same position.
    // Compare every pixel against the untrimmed artwork at its native size.
    auto empty = cards;
    empty[index].icon_path = blank.string();
    Surface240 settled;
    for (int travel : {-40, 40, 0}) {
      auto theme = gb::render::DefaultTheme();
      theme.carousel_x = travel;
      Surface240 background;
      gb::ui::screens::DrawSystems(background, theme, empty, index, lib.status);
      auto expected = background;
      const int x = 68 + travel * 3 / 4;
      expected.BlitScaled(image->pixels.data(), image->width, image->height,
                          x, apps ? 42 : 36, apps ? 105 : 104, apps ? 84 : 96, image->alpha.data());
      const auto actual = draw(travel);
      Check(Same(expected, actual), id + " artwork mismatch at travel " + std::to_string(travel));
      if (travel) continue;
      settled = actual;
      int left = 240, top = 240, right = -1, bottom = -1, visible = 0;
      for (int i = 0; i < 240 * 240; ++i) {
        if (actual.Pixels()[i] == background.Pixels()[i]) continue;
        left = std::min(left, i % 240); right = std::max(right, i % 240);
        top = std::min(top, i / 240); bottom = std::max(bottom, i / 240);
        ++visible;
      }
      Check(visible && left >= 68 && right <= (apps ? 172 : 171) && top >= 36 && bottom <= 131,
            id + " visible bounds");
      Check(distinct.emplace(actual.Pixels() + 36 * 240, actual.Pixels() + 132 * 240).second,
            id + " duplicate icon");
      if (!out.empty()) {
        Capture(out, id, actual);
        report << id << '\t' << item.name << '\t' << image->width << '\t' << image->height << '\t'
               << left << '\t' << top << '\t' << right - left + 1 << '\t' << bottom - top + 1
               << '\t' << visible << '\n';
      }
    }

    if (apps) {
      // A kit without the Apps symlink should still use the embedded
      // Tweetrix. Check the fallback in situ, including its two sparkles.
      auto missing = cards;
      missing[index].icon_path = (tmp.path / "apps-icon.png").string();
      Surface240 fallback, expected;
      const auto theme = gb::render::DefaultTheme();
      gb::ui::screens::DrawSystems(fallback, theme, missing, index, lib.status);
      gb::ui::screens::DrawSystems(expected, theme, empty, index, lib.status);
      expected.BlitScaled(image->pixels.data(), 35, 28, 68, 39, 105, 84, image->alpha.data());
      gb::ui::widgets::DrawSparkle(expected, 84, 56, 4, theme.gold);
      gb::ui::widgets::DrawSparkle(expected, 157, 103, 3, theme.accent);
      Check(std::equal(expected.Pixels() + 39 * 240, expected.Pixels() + 123 * 240,
                       fallback.Pixels() + 39 * 240), "embedded Apps bird differs from Tweetrix");
      if (!out.empty()) Capture(out, "apps-embedded", fallback);
    }

    // Custom icons and logos must be resolved independently. One opaque
    // square makes their aspect-fit centers and exact coverage unambiguous.
    const auto icon_override = custom / (id + "-icon.png");
    const auto logo_override = custom / (id + "-logo.png");
    SolidPng(icon_override, {255, 0, 255, 255});
    auto overridden = BuildSystemCards(lib).at(index);
    Check(overridden.icon_path == icon_override && overridden.logo_path == item.logo_path,
          id + " icon override displaced the label");
    auto expected = empty;
    Surface240 custom_frame;
    const auto theme = gb::render::DefaultTheme();
    gb::ui::screens::DrawSystems(custom_frame, theme, expected, index, lib.status);
    custom_frame.FillRect(72, 36, 96, 96, gb::render::Rgb565(255, 0, 255));
    Check(Same(draw(), custom_frame), id + " custom icon fit");
    fs::remove(icon_override);
    SolidPng(logo_override, {0, 255, 0, 255});
    overridden = BuildSystemCards(lib).at(index);
    Check(overridden.icon_path == item.icon_path && overridden.logo_path == logo_override,
          id + " logo override displaced the icon");
    expected = cards;
    expected[index].logo_path = blank.string();
    gb::ui::screens::DrawSystems(custom_frame, theme, expected, index, lib.status);
    Check(!Same(settled, custom_frame), id + " missing system name");
    custom_frame.FillRect(106, 140, 28, 28, gb::render::Rgb565(0, 255, 0));
    Check(Same(draw(), custom_frame), id + " custom logo fit");
    fs::remove(logo_override);
    Check(Same(draw(), settled), id + " failed to restore bundled art");

    press(Button::A);
    Check(ui.screen == Screen::GameList && lib.current_system_id == id && lib.games.size() == 1,
          id + " card opened the wrong library");
    press(Button::B); press(Button::Right);
  }
  Check(lib.systems[lib.system_selected].id == "apps", "right wrap");
  press(Button::Left); press(Button::Right);
  Check(lib.systems[lib.system_selected].id == "apps", "left wrap");
  if (!out.empty()) Check(bool(report.flush()), "could not write geometry report");
  std::cout << "PASS nine systems, 27 native placements, embedded Tweetrix, 18 custom overrides, restored defaults and navigation\n";
  return 0;
} catch (const std::exception& error) {
  std::cerr << "FAIL " << error.what() << '\n';
  return 1;
}
