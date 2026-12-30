#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include <unistd.h>

#include "db/db.h"
#include "db/queries.h"

namespace {

int failures = 0;

void Expect(const bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
  }
}

struct TempTree {
  std::filesystem::path path;

  TempTree() {
    const auto nonce =
        std::chrono::steady_clock::now().time_since_epoch().count();
    path = std::filesystem::temp_directory_path() /
           ("gamebird-library-scan-" + std::to_string(::getpid()) + "-" +
            std::to_string(nonce));
    std::filesystem::create_directories(path);
  }

  ~TempTree() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
  }
};

void WriteText(const std::filesystem::path& path, const std::string& value) {
  std::ofstream out(path, std::ios::binary);
  out << value;
}

gb::db::ScanStats Scan(gb::db::Database& db,
                       const std::filesystem::path& root,
                       const std::filesystem::path& systems) {
  gb::db::ScanConfig config;
  config.systems_dir = systems.string();
  config.override_roots = {root.string()};
  gb::db::ScanStats stats;
  Expect(gb::db::RunIncrementalScan(db, config, stats),
         "incremental scan succeeds");
  return stats;
}

}  // namespace

int main() {
  {
    namespace fs = std::filesystem;
    TempTree tree;
    const auto apps = tree.path / "apps";
    const auto profiles = fs::path(__FILE__).parent_path().parent_path() / "config/systems.d";
    fs::create_directories(apps);
    gb::db::Database catalog;
    Expect(catalog.Open((tree.path / "catalog.db").string()) && catalog.InitSchema(), "create factory library");
    WriteText(apps / "nest-demo.gbgame", R"({"managed_by":"gamebird-nest","title":"Demo!"})");
    const auto icon = apps / "nest-demo.png";
    WriteText(icon, "local cover");
    Expect(Scan(catalog, apps, profiles).present_games == 1, "only the launcher is playable");
    std::vector<gb::db::GameSummary> games;
    Expect(catalog.ListGamesBySystem("apps", false, games) && games.size() == 1, "factory game discovered");
    if (games.empty()) return 1;
    const auto id = games.front().id;
    gb::db::GameDetails details;
    Expect(catalog.GetGameDetails(id, details) && details.box_art_path == icon,
           "first scan registers the launcher PNG without opening Nest or scraping");
    catalog.UpsertGameBoxArt(id, "");
    fs::remove(icon);
    Scan(catalog, apps, profiles);
    Expect(catalog.GetGameDetails(id, details) && details.box_art_path.empty(), "missing icon remains optional");
    WriteText(icon, "restored");
    Scan(catalog, apps, profiles);
    Expect(catalog.GetGameDetails(id, details) && details.box_art_path == icon,
           "rescan repairs an existing game without cover art");
    catalog.UpsertGameBoxArt(id, "custom.png");
    Scan(catalog, apps, profiles);
    Expect(catalog.GetGameDetails(id, details) && details.box_art_path == "custom.png",
           "launcher art leaves a custom cover intact");
  }
  {
    namespace fs = std::filesystem;
    TempTree tree;
    const auto roms = tree.path / "roms";
    const auto profiles = fs::path(__FILE__).parent_path().parent_path() / "config/systems.d";
    gb::db::Database catalog;
    Expect(catalog.Open((tree.path / "catalog.db").string()) && catalog.InitSchema(), "create kit library");
    for (const char* name : {"gb/test.GB", "gbc/test.gbc", "gba/test.gba", "nes/test.nes",
                             "genesis/test.md", "genesis/test.bin", "genesis/test.gen", "nes/test.zip",
                             "gb/test.srm", "gb/._test.gb", "gba/wrong.nes", "unassigned.zip", "loose.bin"}) {
      fs::create_directories((roms / name).parent_path());
      WriteText(roms / name, "synthetic");
    }
    WriteText(roms / "gb/empty.gb", "");
    Expect(Scan(catalog, roms, profiles).present_games == 8, "scan only valid folder and extension pairs");
    std::vector<gb::db::GameSummary> games;
    for (const std::string id : {"gb", "gbc", "gba", "nes", "genesis"}) {
      const unsigned count = id == "genesis" ? 3 : id == "nes" ? 2 : 1;
      Expect(catalog.ListGamesBySystem(id, false, games) && games.size() == count, id + " scan");
    }
    fs::remove(roms / "gb/test.GB");
    Scan(catalog, roms, profiles);
    Expect(catalog.ListGamesBySystem("gb", true, games) && games.empty(), "last removal leaves no GB games");
    WriteText(roms / "gb/test.GB", "restored");
    Scan(catalog, roms, profiles);
    Expect(catalog.ListGamesBySystem("gb", false, games) && games.size() == 1, "re-added GB game reappears");
  }
  TempTree temp;
  const auto systems = temp.path / "systems.d";
  const auto root = temp.path / "roms";
  const auto offline_root = temp.path / "roms.offline";
  const auto snes_dir = root / "snes";
  const auto rom = snes_dir / "Super Metroid.sfc";
  const auto save = snes_dir / "Super Metroid.srm";
  std::filesystem::create_directories(systems);
  std::filesystem::create_directories(snes_dir);
  WriteText(systems / "snes.json",
            R"({"id":"snes","name":"Super Nintendo","rom_extensions":[".sfc"],"launch_type":"retroarch","launch_template":"retroarch {rom_path}"})");
  WriteText(rom, "ROM");
  WriteText(save, "SAVE");

  gb::db::Database db;
  Expect(db.Open((temp.path / "catalog.db").string()), "open catalog");
  Expect(db.InitSchema(), "initialize catalog schema");

  auto stats = Scan(db, root, systems);
  Expect(stats.roots_ok == 1 && stats.roots_unavailable == 0,
         "available root is healthy");
  Expect(stats.present_games == 1 && stats.missing_games == 0,
         "new ROM is present and its save sidecar is ignored");
  Expect(stats.roots.size() == 1 && stats.roots[0].status == "ok",
         "healthy root state is reported");

  std::filesystem::rename(root, offline_root);
  stats = Scan(db, root, systems);
  Expect(stats.roots_ok == 0 && stats.roots_unavailable == 1,
         "missing root is storage-unavailable");
  Expect(stats.present_games == 1 && stats.missing_games == 0,
         "temporary storage loss preserves the game catalog");
  Expect(stats.roots.size() == 1 && stats.roots[0].status == "unavailable",
         "unavailable root state is persisted and reported");

  std::filesystem::rename(offline_root, root);
  std::filesystem::remove(rom);
  stats = Scan(db, root, systems);
  Expect(stats.roots_ok == 1 && stats.roots_unavailable == 0,
         "restored empty root is scanned successfully");
  Expect(stats.present_games == 0 && stats.missing_games == 1,
         "ROM deleted from available storage is marked missing");

  WriteText(rom, "ROM");
  stats = Scan(db, root, systems);
  Expect(stats.present_games == 1 && stats.missing_games == 0,
         "restored ROM becomes present again");

  std::vector<gb::db::LibraryRootState> roots;
  Expect(db.ListLibraryRoots(roots) && roots.size() == 1,
         "library root health can be listed for diagnostics");
  Expect(!roots.empty() && roots.front().status == "ok" &&
             roots.front().files_seen == 1,
         "final root health contains scan details");

  const auto empty_mount = temp.path / "empty-mount";
  const auto absent_rom = empty_mount / "snes" / "Old Game.sfc";
  std::filesystem::create_directories(empty_mount);
  const auto stable_empty_mount =
      std::filesystem::absolute(empty_mount).lexically_normal().string();
  Expect(db.UpsertGame(gb::db::GameRecord{
             .system_id = "snes",
             .library_root = stable_empty_mount,
             .path = absent_rom.string(),
             .filename = absent_rom.filename().string(),
             .title = "Old Game",
             .sort_title = "old game",
             .size_bytes = 3,
             .mtime = 1,
         }),
         "seed catalog history for an empty mount point");
  stats = Scan(db, empty_mount, systems);
  Expect(stats.roots_unavailable == 1 && stats.present_games == 2,
         "first empty mount observation preserves catalog history");
  Expect(!stats.roots.empty() && stats.roots.front().device_id == 0,
         "empty mount does not establish a trusted device baseline");
  stats = Scan(db, empty_mount, systems);
  Expect(stats.roots_unavailable == 1 && stats.present_games == 2,
         "repeated empty mount observations remain conservative");

  if (failures != 0) {
    std::cerr << failures << " library scan assertion(s) failed\n";
    return 1;
  }
  std::cout << "library scan tests passed\n";
  return 0;
}
