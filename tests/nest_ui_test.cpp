// Exercise the native controller's screen models without network access.
#include "../src/ui/screens/nest.cpp"

#include <fstream>
#include <iostream>
#include <thread>
#include <unistd.h>
#include <png.h>

namespace gb::ui::screens {
struct NestControllerTestAccess {
  using Result = NestController::Impl::Result;
  static NestController::Impl& State(NestController& controller) { return *controller.impl_; }
};
}

namespace {
int failures = 0;
void Expect(const bool condition, const char* message) {
  if (!condition) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
}
void Save(const std::filesystem::path& dir, const std::string& name,
          const gb::render::Surface240& surface) {
  if (dir.empty()) return;
  std::filesystem::create_directories(dir);
  std::ofstream out(dir / (name + ".ppm"), std::ios::binary);
  out << "P6\n240 240\n255\n";
  for (int i = 0; i < 240 * 240; ++i) {
    const auto p = surface.Pixels()[i];
    const char pixel[] = {static_cast<char>(((p >> 11) & 31) * 255 / 31),
                          static_cast<char>(((p >> 5) & 63) * 255 / 63),
                          static_cast<char>((p & 31) * 255 / 31)};
    out.write(pixel, 3);
  }
}
void Wait(gb::ui::screens::NestController& controller) {
  for (int i = 0; i < 2000 && controller.Busy(); ++i) {
    controller.Tick();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  Expect(!controller.Busy(), "local background task completes");
}
bool ReadableLineMatches(const gb::render::Surface240& surface, const int y,
                         const std::string& text, const std::uint16_t color) {
  gb::render::Surface240 expected;
  gb::ui::widgets::DrawReadableText(expected, 8, y, text, color);
  for (int row = y; row < y + 11; ++row)
    for (int x = 8; x < 224; ++x)
      if ((surface.Pixels()[row * 240 + x] == color) !=
          (expected.Pixels()[row * 240 + x] == color)) return false;
  return true;
}
}

int main(int argc, char** argv) {
  using gb::platform::Button;
  using gb::ui::screens::NestController;
  using gb::ui::screens::NestControllerTestAccess;
  namespace fs = std::filesystem;
  const auto dir = fs::temp_directory_path() / ("gamebird-nest-ui-" + std::to_string(getpid()));
  const fs::path previews = argc > 1 ? argv[1] : "";
  fs::create_directories(dir);
  auto config = gb::nest::DefaultConfig();
  config.data_dir = dir / "state";
  config.games_dir = dir / "games";
  config.launchers_dir = dir / "apps";
  config.legacy_data_dir = dir / "no-legacy-state";
  config.legacy_games_dir = dir / "no-legacy-games";
  config.device_id = "ui-test";
  config.api_base_url = "file://" + (dir / "offline-api").string();
  config.cdn_base_url = "file://" + (dir / "offline-cdn").string();
  NestController controller(config);
  controller.Open(); Wait(controller);
  auto& s = NestControllerTestAccess::State(controller);
  using View = decltype(s.view);
  using Work = decltype(s.working);
  const auto theme = gb::render::DefaultTheme();
  gb::render::Surface240 surface;
  gb::render::Surface240 backdrop;
  backdrop.Clear(gb::ui::screens::kNestBackground);
  auto draw = [&](const std::string& name) {
    controller.Draw(surface, theme);
    bool margins = true;
    for (int y = 0; y < 240; ++y)
      for (const int x : {0, 1, 238, 239})
        margins &= surface.Pixels()[y * 240 + x] == backdrop.Pixels()[y * 240 + x];
    Expect(margins, "Nest keeps a plain background and clear outside margins");
    Save(previews, name, surface);
  };
  draw("01-nest-home");
  Expect(gb::ui::screens::PlainText("Hatchling\xe2\x80\x99s nest") == "Hatchling's nest",
         "store typographic apostrophes use the font's readable ASCII equivalent");
  Expect(surface.Pixels()[48 * 240 + 8] == theme.accent, "catalog is the first highlighted Nest action");
  controller.HandleButton(Button::Up);
  Expect(s.home_selected == 5, "home navigation wraps");
  draw("01b-nest-home-scrolled");
  Expect(surface.Pixels()[148 * 240 + 8] == theme.accent,
         "scrolling home keeps the last action visibly selected");
  controller.HandleButton(Button::Down);
  Expect(s.home_selected == 0, "home returns to browse action");

  gb::nest::Entry game;
  game.id = game.slug = "sky-garden";
  game.title = "Sky Garden";
  game.version = "1.2.0";
  game.description = "Explore floating gardens and bring their colors back to life. A relaxing adventure made for your Game Bird. Find secret paths and help the birds build a new home.";
  game.icon_url = "fixture-icon";
  game.screenshot_urls = {"fixture-screenshot"};
  game.tags = {"Adventure", "Single player"}; game.rating = 4.7;
  // Cache a small piece of fixture artwork, exercising the real PNG renderer.
  png_image image{}; image.version = PNG_IMAGE_VERSION;
  image.width = image.height = 64; image.format = PNG_FORMAT_RGB;
  std::vector<unsigned char> pixels(64 * 64 * 3);
  for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
    const int i = (y * 64 + x) * 3;
    pixels[i] = static_cast<unsigned char>(45 + y);
    pixels[i + 1] = static_cast<unsigned char>(95 + x * 2);
    pixels[i + 2] = static_cast<unsigned char>(130 + y);
  }
  Expect(png_image_write_to_file(&image, (dir / "art.png").c_str(), 0, pixels.data(), 0, nullptr), "write UI artwork fixture");
  s.image_paths[game.screenshot_urls.front()] = (dir / "art.png").string();
  s.catalog.entries = {game, game, game};
  s.catalog.entries[1].title = "Little Robot"; s.catalog.entries[2].title = "Nest Racer";
  s.catalog.total = 45; s.catalog.total_pages = 2;
  s.cached = s.catalog.entries;
  s.view = View::Catalog;
  draw("01c-nest-missing-cover");
  gb::render::Surface240 expected = backdrop;
  gb::ui::widgets::DrawBird(expected, {85, 76, 70, 56});
  bool matches = true;
  for (int y = 76; y < 132; ++y)
    for (int x = 85; x < 155; ++x)
      matches &= surface.Pixels()[y * 240 + x] == expected.Pixels()[y * 240 + x];
  Expect(matches, "missing cover uses the shell's Tweetrix sprite");
  s.image_paths[game.icon_url] = (dir / "art.png").string();
  const auto artwork_bounds_match = [&](const int left, const int top, const int size) {
    // The fixture uses a color range distinct from Nest's background, text and panels.
    int min_x = 240, min_y = 240, max_x = -1, max_y = -1;
    for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) {
      const auto pixel = surface.Pixels()[y * 240 + x];
      const int red = (pixel >> 11) & 31, blue = pixel & 31;
      if (red < 5 || red > 13 || blue < 16 || blue > 24) continue;
      min_x = std::min(min_x, x); min_y = std::min(min_y, y);
      max_x = std::max(max_x, x); max_y = std::max(max_y, y);
    }
    return min_x == left && min_y == top && max_x == left + size - 1 && max_y == top + size - 1;
  };
  draw("02-nest-catalog");
  Expect(surface.Pixels()[33 * 240 + 192] == theme.gold, "catalog draws the average star beside the art");
  Expect(gb::ui::screens::RatingValue(game.rating) == "4.7" &&
         gb::ui::screens::Rating(game.rating) == "4.7 / 5", "browse and detail use the same precision");
  s.catalog.entries[0].rating.reset();
  draw("02-nest-unrated");
  Expect(surface.Pixels()[33 * 240 + 192] == theme.panel_border &&
         gb::ui::screens::RatingValue({}) == "--", "missing average has a distinct placeholder");
  s.catalog.entries[0].rating = 0;
  draw("02-nest-zero");
  Expect(surface.Pixels()[33 * 240 + 192] == theme.gold &&
         gb::ui::screens::RatingValue(0) == "0.0", "a real zero is a rating");
  s.catalog.entries[0].rating = game.rating;
  Expect(artwork_bounds_match(44, 28, 152), "catalog shows square cover art at 152 pixels high");
  bool footer_gap_clear = true;
  for (int x = 8; x < 232; ++x)
    footer_gap_clear &= surface.Pixels()[224 * 240 + x] == backdrop.Pixels()[224 * 240 + x];
  Expect(footer_gap_clear, "readable footer lines retain a clear gap");
  s.catalog.entries[0].title = "Hungry Hatchling Deluxe";
  draw("02b-nest-long-title");
  Expect(artwork_bounds_match(52, 28, 136), "two-line titles retain large separate artwork");
  bool title_footer_gap_clear = true;
  for (int x = 8; x < 232; ++x)
    title_footer_gap_clear &= surface.Pixels()[204 * 240 + x] == backdrop.Pixels()[204 * 240 + x];
  Expect(title_footer_gap_clear, "wrapped game titles stay above the footer");
  s.catalog.entries[0].title = game.title;
  controller.HandleButton(Button::Down);
  Expect(s.catalog_selected == 1 && s.screenshot == 0, "down selects the next featured game");
  controller.HandleButton(Button::Right);
  Expect(s.screenshot == 1, "right opens a game screenshot");
  controller.HandleButton(Button::X);
  Expect(s.view == View::Artwork && s.art_return == View::Catalog,
         "X opens the catalog artwork viewer");
  draw("02c-nest-artwork");
  Expect(artwork_bounds_match(14, 4, 212), "artwork viewer expands square images to 212 pixels high");
  controller.HandleButton(Button::Left);
  Expect(s.screenshot == 0 && s.CurrentImage() == game.icon_url, "artwork viewer returns to cover art");
  controller.HandleButton(Button::Right);
  controller.HandleButton(Button::A);
  Expect(s.view == View::Artwork && !controller.Busy() && s.launch_path.empty(),
         "artwork confirmation never starts an install or a game");
  controller.HandleButton(Button::B);
  Expect(s.view == View::Catalog && s.catalog_selected == 1 && s.screenshot == 1,
         "leaving artwork restores the selected game and image");
  controller.HandleButton(Button::B);
  Expect(s.view == View::Home, "B returns catalog to Nest home");
  s.view = View::Catalog; s.catalog.offline = true; s.catalog_selected = 0;
  draw("03-nest-offline-catalog");

  gb::nest::Manifest manifest;
  static_cast<gb::nest::Entry&>(manifest) = game;
  manifest.author = "Game Bird Studio"; manifest.release_date = "2026-10-10";
  manifest.rating_count = 24;
  manifest.download.version = game.version; manifest.download.size_bytes = 12451840;
  manifest.changelog = {{"1.2.0", "2026-10-10", {"New sky islands", "Improved controls"}}};
  s.manifest = manifest; s.view = View::Detail; s.screenshot = 0;
  draw("04-nest-details");
  Expect(artwork_bounds_match(44, 28, 152), "details initially give the cover the same large area");
  controller.HandleButton(Button::Down);
  Expect(s.scroll == 1, "down switches the cover to the readable information page");
  draw("04b-nest-details-reader");
  Expect(ReadableLineMatches(surface, 70, s.DetailLines().front(), theme.text),
         "the information reader starts with the first complete line");
  controller.HandleButton(Button::Select);
  Expect(s.view == View::Artwork && s.art_return == View::Detail,
         "Select opens artwork without using the installed-game remove action");
  controller.HandleButton(Button::Right);
  controller.HandleButton(Button::B);
  Expect(s.view == View::Detail && s.scroll == 1 && s.screenshot == 1,
         "leaving detail artwork preserves reader and screenshot positions");
  for (int i = 0; i < 50; ++i) controller.HandleButton(Button::Down);
  const auto detail_lines = s.DetailLines();
  Expect(s.scroll == static_cast<int>(detail_lines.size()) - gb::ui::screens::kDetailRows + 1,
         "detail scrolling reaches the final description and changelog page");
  draw("05-nest-details-scrolled");
  Expect(ReadableLineMatches(surface, 70 + (gb::ui::screens::kDetailRows - 1) * 16,
                             detail_lines.back(), theme.text),
         "the reader renders its final line above the controls");
  for (int i = 0; i < 50; ++i) controller.HandleButton(Button::Up);
  Expect(s.scroll == 0, "scrolling up returns from information to the large cover");

  gb::nest::InstalledGame installed;
  installed.id = game.slug; installed.title = game.title;
  installed.installed_version = game.version;
  installed.install_path = config.games_dir / game.slug; installed.launcher_path = config.launchers_dir / "nest-sky-garden.gbgame";
  installed.package_format_version = 1;
  installed.icon_url = "installed-icon";
  s.image_paths[installed.icon_url] = (dir / "art.png").string();
  s.installed = {{game.slug, installed}}; s.ratings = {{game.slug, 4}};
  s.view = View::Installed;
  draw("06-nest-installed");
  Expect(s.CurrentImage() == installed.icon_url && artwork_bounds_match(44, 28, 152),
         "installed games display their saved store artwork at featured size");
  const std::vector<std::uint16_t> installed_content(surface.Pixels(), surface.Pixels() + 205 * 240);
  s.message = "Rating saved. Thank you!";
  draw("06b-nest-installed-notice");
  Expect(std::equal(installed_content.begin(), installed_content.end(), surface.Pixels()),
         "installed notices preserve the entire cover and large game title");
  Expect(ReadableLineMatches(surface, 226, s.message, gb::ui::screens::kNestMuted),
         "installed notices appear in the footer");
  s.installed.at(game.slug).icon_url.clear();
  Expect(s.CurrentImage() == game.icon_url, "legacy installed art falls back to cached catalog metadata");
  auto second_installed = installed;
  second_installed.id = "zen-puzzle"; second_installed.title = "Zen Puzzle";
  s.installed[second_installed.id] = second_installed;
  controller.HandleButton(Button::Down);
  Expect(s.installed_selected == 1 && s.CurrentImage() == second_installed.icon_url,
         "installed gallery navigation selects the next game's saved artwork");
  Expect(s.message.empty(), "changing the installed game clears the previous notice");
  controller.HandleButton(Button::Up);
  s.installed.erase(second_installed.id);
  controller.HandleButton(Button::Y);
  Expect(s.view == View::Rating && s.pending_rating == 4, "installed games offer saved rating");
  controller.HandleButton(Button::Right);
  controller.HandleButton(Button::Right);
  Expect(s.pending_rating == 5, "rating clamps at five stars");
  draw("07-nest-rating");
  controller.HandleButton(Button::B);
  Expect(s.view == View::Installed, "cancelling rating restores installed list");

  s.view = View::Updates;
  s.updates = {{game.slug, game.title, "1.1.0", "1.2.0"}};
  draw("08-nest-updates");
  s.view = View::Filters;
  s.tags = {{"single", "Single player", "players"}, {"adventure", "Adventure", "genre"}, {"pixel", "Pixel art", "style"}};
  s.filter_selected = 2;
  controller.HandleButton(Button::A);
  Expect(s.draft_rating == 4, "four star rating filter toggles");
  s.filter_selected = 5; controller.HandleButton(Button::A);
  Expect(s.draft_tags == std::vector<std::string>{"adventure"}, "tag filters toggle by ID");
  draw("09-nest-filters");
  controller.HandleButton(Button::Down);
  draw("09b-nest-filters-scrolled");
  Expect(s.filter_selected == 6 && surface.Pixels()[148 * 240 + 8] == theme.accent,
         "the last filter remains visible as the larger rows scroll");
  controller.HandleButton(Button::A);
  Expect(std::find(s.draft_tags.begin(), s.draft_tags.end(), "pixel") != s.draft_tags.end(),
         "the last scrolled filter can still be toggled");
  controller.HandleButton(Button::X);
  Expect(!s.draft_rating && s.draft_tags.empty(), "X clears all filters");

  s.view = View::Parental; s.parental_enabled = s.parental_locked = true;
  draw("10-nest-parental");
  controller.HandleButton(Button::A);
  Expect(s.view == View::Pin, "locked parental settings require PIN");
  controller.HandleButton(Button::Up); controller.HandleButton(Button::Right);
  Expect(s.pin[0] == 1 && s.pin_cursor == 1, "PIN digits use controller navigation");
  draw("11-nest-pin");
  controller.HandleButton(Button::B);

  auto mature = game; mature.slug = mature.id = "mature"; mature.mature_content = true;
  s.cached.push_back(mature); s.catalog.entries.push_back(mature);
  auto mature_installed = installed; mature_installed.id = mature.slug;
  s.installed[mature.slug] = mature_installed;
  auto unclassified = installed; unclassified.id = "legacy-without-metadata";
  s.installed[unclassified.id] = unclassified;
  s.FilterMature();
  Expect(s.VisibleInstalled().size() == 1, "parental PIN hides mature installed games offline");
  Expect(std::none_of(s.catalog.entries.begin(), s.catalog.entries.end(), [](const auto& entry) { return entry.mature_content; }), "parental PIN filters saved catalog");

  s.view = View::Developer; s.code = "GB-4821";
  draw("12-nest-developer-code");
  s.view = View::Transfer; s.working = Work::Install;
  s.progress_percent = 62; s.progress_stage = "Downloading game package";
  s.message = "Your game will appear in Apps.";
  std::promise<NestControllerTestAccess::Result> download;
  s.future = download.get_future();
  draw("13-nest-transfer");
  download.set_value(NestControllerTestAccess::Result{});
  s.future.get();
  s.transfer_success = true; s.progress_percent = 100; s.message = "Installed and ready to play";
  draw("14-nest-installed-success");
  s.view = View::Remove;
  draw("15-nest-remove-confirmation");
  s.view = View::Catalog; s.error = "Could not reach the catalog. Check your connection and try again.";
  draw("16-nest-network-error");

  fs::create_directories(config.games_dir);
  std::ofstream(config.data_dir / "installed_games.json") <<
      "{\"games\":[{\"id\":\"sky-garden\",\"title\":\"Sky Garden\",\"installed_version\":\"1.2.0\",\"install_path\":\"" <<
      installed.install_path.string() << "\",\"package_format_version\":1,\"installed_files\":[],\"launcher_path\":\"" << installed.launcher_path.string() << "\"}]}";
  s.parental_enabled = s.parental_locked = false;
  s.Details(game.slug, View::Installed); Wait(controller);
  Expect(s.manifest && s.manifest->title == game.title && s.error.empty(), "installed details work offline without a cached manifest");
  Expect(s.message == "Offline / installed game", "local details explain offline state");
  controller.HandleButton(Button::X);
  Expect(s.view == View::Remove, "offline installed games can still be removed");
  controller.HandleButton(Button::B);
  controller.HandleButton(Button::A);
  Expect(s.launch_path == installed.launcher_path.string(), "offline installed game can request normal shell launch");
  Expect(controller.TakeLaunchPath() == installed.launcher_path.string(), "shell consumes registered Nest launcher path");
  Wait(controller);
  static_cast<gb::nest::Entry&>(*s.manifest) = mature;
  s.parental_enabled = true; s.parental_locked = false; s.force_locked = false;
  s.launch_path = installed.launcher_path.string();
  controller.TakeLaunchPath();
  Expect(s.view == View::Home, "relocking after mature game launch cannot leave a blank details screen");
  Wait(controller);
  controller.ReportStatus("The game could not be launched. Try again from the game details.", true);
  s.Start({Work::Refresh, View::Home, [](gb::nest::Service&, const auto&) { return NestControllerTestAccess::Result{}; }});
  Wait(controller);
  Expect(s.external_error && !s.error.empty(), "launch failures remain visible across background relock results");
  draw("17-nest-launch-error");
  controller.HandleButton(Button::B);
  Expect(!s.external_error && s.error.empty(), "B dismisses the shell launch error");

  // A queued catalog task must never be able to discard the session relock.
  Expect(s.service->SetPin("1234") && s.service->Unlock("1234"), "prepare unlocked PIN session");
  s.error.clear(); s.parental_enabled = true; s.parental_locked = false; s.force_locked = false;
  s.Home();
  auto entered = std::make_shared<std::promise<void>>();
  auto entered_signal = entered->get_future();
  auto release = std::make_shared<std::promise<void>>();
  auto release_signal = std::make_shared<std::future<void>>(release->get_future());
  s.Start({Work::Refresh, View::Home, [entered, release_signal](gb::nest::Service&, const auto&) {
    entered->set_value(); release_signal->wait(); return NestControllerTestAccess::Result{};
  }});
  entered_signal.wait();
  Expect(controller.HandleButton(Button::B), "B from Nest home exits to the shell");
  Expect(s.parental_locked && s.force_locked, "Nest exit locks UI immediately");
  controller.Open();
  Expect(s.parental_locked, "reopening Nest cannot show unlocked cached content");
  s.Start({Work::Refresh, View::Home, [](gb::nest::Service& api, const auto&) {
    if (!api.ParentalLocked()) throw std::runtime_error("Queued request discarded PIN relock");
    return NestControllerTestAccess::Result{};
  }});
  release->set_value();
  Wait(controller);
  Expect(s.error.empty() && s.service->ParentalLocked(), "replaced pending request still relocks backend session");
  fs::remove_all(dir);
  if (failures) return 1;
  std::cout << "Nest controller screens passed\n";
  return 0;
}
