#include "core/play_session.h"

#include <cstdint>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <string_view>
#include <unistd.h>

namespace gb::core {
namespace {
namespace fs = std::filesystem;
constexpr char kSpiMode[] = "N64 Fast Mode (SPI)";
fs::path DataDirectory(const std::string& db_path) {
  return fs::absolute(db_path).parent_path();
}
bool NonemptyFile(const fs::path& path) {
  std::error_code ec;
  return fs::is_regular_file(path, ec) && fs::file_size(path, ec) > 0 && !ec;
}

// Check big-endian US rev 0 cartridges independently of the catalog title.
using CartridgeCrc = std::array<unsigned char, 8>;
constexpr CartridgeCrc kSmash{0x91, 0x6b, 0x8b, 0x5b, 0x78, 0x0b, 0x85, 0xa4};
constexpr CartridgeCrc kExtremeG{0xfd, 0xa2, 0x45, 0xd2, 0xa7, 0x4a, 0x3d, 0x47};
constexpr CartridgeCrc kArmyMen{0x86, 0x2c, 0x06, 0x57, 0x8d, 0xfd, 0x89, 0x6d};
enum class Cartridge { Other, Smash, ExtremeG, ArmyMen };
Cartridge IdentifyCartridge(const std::string& path) {
  unsigned char header[64];
  std::ifstream input(path, std::ios::binary);
  if (!input.read(reinterpret_cast<char*>(header), sizeof header)) return Cartridge::Other;
  constexpr unsigned char magic[] = {0x80, 0x37, 0x12, 0x40};
  if (!std::equal(std::begin(magic), std::end(magic), header) ||
      header[62] != 'E' || header[63] != 0) return Cartridge::Other;
  if (std::equal(kArmyMen.begin(), kArmyMen.end(), header + 16)) return Cartridge::ArmyMen;
  if (std::equal(kSmash.begin(), kSmash.end(), header + 16)) return Cartridge::Smash;
  if (std::equal(kExtremeG.begin(), kExtremeG.end(), header + 16)) return Cartridge::ExtremeG;
  return Cartridge::Other;
}
bool AtomicText(const fs::path& path, const std::string& text, std::string& error) {
  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);
  if (ec) { error = ec.message(); return false; }
  const auto tmp = path.string() + ".tmp-" + std::to_string(::getpid());
  std::ofstream out(tmp, std::ios::trunc);
  out << text;
  out.close();
  if (!out) { error = "Could not write " + tmp; fs::remove(tmp, ec); return false; }
  fs::rename(tmp, path, ec);
  if (ec) { error = ec.message(); fs::remove(tmp, ec); return false; }
  return true;
}
bool AtomicCopy(const fs::path& source, const fs::path& target, std::string& error) {
  const auto tmp = target.string() + ".tmp-" + std::to_string(::getpid());
  std::error_code ec;
  fs::copy_file(source, tmp, fs::copy_options::overwrite_existing, ec);
  if (!ec) fs::rename(tmp, target, ec);
  if (ec) { error = ec.message(); fs::remove(tmp, ec); return false; }
  return true;
}
bool ManualStateName(const std::string& name) {
  const auto pos = name.rfind(".state");
  if (pos == std::string::npos) return false;
  const auto suffix = name.substr(pos + 6);
  return std::all_of(suffix.begin(), suffix.end(), [](char c) { return c >= '0' && c <= '9'; });
}
std::string Identity(const std::string& path) {
  std::error_code ec;
  const auto absolute = fs::weakly_canonical(fs::absolute(path), ec);
  std::string result = (ec ? fs::path(path) : absolute).string();
  const auto size = fs::file_size(path, ec);
  if (!ec) result += ":" + std::to_string(size);
  const auto time = fs::last_write_time(path, ec);
  if (!ec) result += ":" + std::to_string(time.time_since_epoch().count());
  return result;
}
}  // namespace

bool LoadBrowseState(const std::string& db_path, BrowseState& out) {
  out = {};
  std::ifstream in(DataDirectory(db_path) / "browse-state");
  std::string magic;
  BrowseState value;
  if (!(in >> magic) || magic != "GAMEBIRD-BROWSE-1" ||
      !(in >> std::quoted(value.screen) >> std::quoted(value.view) >>
        std::quoted(value.system_id))) return false;
  if ((value.screen != "systems" && value.screen != "games") ||
      (value.view != "system" && value.view != "recent" && value.view != "favorites")) return false;
  std::string key;
  int id;
  while (in >> std::quoted(key)) {
    if (!(in >> id) || id <= 0 || key.size() > 512 || value.selected_games.size() >= 1024) return false;
    value.selected_games[key] = id;
  }
  if (!in.eof()) return false;
  out = std::move(value);
  return true;
}
bool SaveBrowseState(const std::string& db_path, const BrowseState& state,
                     std::string& error) {
  std::ostringstream out;
  out << "GAMEBIRD-BROWSE-1\n" << std::quoted(state.screen) << ' '
      << std::quoted(state.view) << ' ' << std::quoted(state.system_id) << '\n';
  for (const auto& [key, id] : state.selected_games)
    out << std::quoted(key) << ' ' << id << '\n';
  return AtomicText(DataDirectory(db_path) / "browse-state", out.str(), error);
}

fs::path ContinueDirectory(const std::string& db_path, const EffectiveLaunch& launch) {
  // Stable across processes; changed ROMs/cores cannot silently load old states.
  std::string identity = Identity(launch.info.rom_path) + "\n" + Identity(launch.effective_core);
  // SPI uses the installed core. Keep its session independent from Standard.
  if (launch.core_source == kSpiMode) identity += "\nspi";
  std::uint64_t hash = 14695981039346656037ULL;
  for (unsigned char c : identity) { hash ^= c; hash *= 1099511628211ULL; }
  std::ostringstream key;
  key << launch.info.game_id << '-' << std::hex << hash;
  return DataDirectory(db_path) / "continue" / key.str();
}
bool HasContinueSave(const std::string& db_path, const EffectiveLaunch& launch, bool backup) {
  return launch.info.launch_type == "retroarch" && !launch.effective_core.empty() &&
         NonemptyFile(ContinueDirectory(db_path, launch) / (backup ? "previous.auto" : "current.auto"));
}
fs::path PlayResultPath(const std::string& db_path, int game_id) {
  return DataDirectory(db_path) / "continue" / ("result-" + std::to_string(game_id));
}

void AppendRetroArchConfig(std::vector<std::string>& argv, const std::string& path) {
  std::vector<std::string> clean;
  std::string configs;
  auto append = [&](const std::string& config) {
    if (config.empty()) return;
    if (!configs.empty()) configs += '|';
    configs += config;
  };
  for (std::size_t i = 0; i < argv.size(); ++i) {
    if (argv[i] == "--appendconfig" && i + 1 < argv.size()) append(argv[++i]);
    else if (argv[i].starts_with("--appendconfig=")) append(argv[i].substr(15));
    else clean.push_back(argv[i]);
  }
  append(path);
  clean.push_back("--appendconfig");
  clean.push_back(configs);
  argv = std::move(clean);
}

bool SelectN64FastMode(const std::string& db_path, EffectiveLaunch& launch, bool requested) {
  if (launch.info.system_id != "n64" || launch.info.launch_type != "retroarch" || launch.info.rom_path.empty() ||
      fs::path(launch.effective_core).filename() != "mupen64plus_libretro.so") return false;

  // Only the original -L template is supported. Preserve explicit overrides.
  auto flag = std::find(launch.argv.begin(), launch.argv.end(), "-L");
  if ((!launch.merged_override.core_path.empty() && !launch.n64_fast_requested) ||
      flag == launch.argv.end() ||
      std::next(flag) == launch.argv.end() || *std::next(flag) != launch.effective_core) return false;
  // Only measured cartridges opt in automatically.
  requested = requested || launch.n64_fast_requested;
  const char* selected = std::getenv("GAMEBIRD_N64_FAST_ROM");
  if (!requested && selected && *selected && launch.info.rom_path != selected) return false;
  const auto cartridge = IdentifyCartridge(launch.info.rom_path);
  if (cartridge == Cartridge::Other && !requested && !(selected && *selected)) return false;
  const auto cores = fs::path(launch.effective_core).parent_path();
  const char* spi = std::getenv("GAMEBIRD_N64_SPI");
  const fs::path library = spi && *spi ? fs::path(spi) : cores / kN64SpiLibrary;
  // The display optimization works without changing game rendering. Prefer it
  // for unlisted cartridges only when the owner opted in via Launch Options.
  // Preserve --n64-fast and GAMEBIRD_N64_FAST_ROM as core benchmark controls.
  const bool try_spi = cartridge == Cartridge::Other && launch.n64_fast_requested &&
                       NonemptyFile(library);
  if (cartridge == Cartridge::Smash || cartridge == Cartridge::ArmyMen || try_spi) {
    if (std::getenv("LD_PRELOAD")) return false;
    if (!library.is_absolute() || library.extension() != ".so" ||
        library.string().find_first_of(" :\t\r\n") != std::string::npos ||
        !NonemptyFile(library) || !std::ifstream(library)) return false;
    launch.environment["LD_PRELOAD"] = library.string();
    launch.core_source = kSpiMode;
    return true;
  }
  if (spi && *spi) return false;
  const char* path = std::getenv("GAMEBIRD_N64_FAST_CORE");
  const fs::path core = path && *path ? fs::path(path) : cores / kN64FastCore;
  std::error_code ec;
  if (!core.is_absolute() || core.extension() != ".so" || !NonemptyFile(core) ||
      !std::ifstream(core) || fs::equivalent(core, launch.effective_core, ec)) return false;

  *std::next(flag) = core.string();
  launch.effective_core = core.string();
  launch.core_source = "N64 Fast Mode";
  // PlaySession creates this per-ROM, per-core directory before exec.
  launch.environment["GAMEBIRD_N64_SHADER_KEYS"] =
      (ContinueDirectory(db_path, launch) / "combiner.keys").string();
  return true;
}

PlaySession::~PlaySession() {
  if (!staging_.empty()) { std::error_code ec; fs::remove_all(staging_, ec); }
}
fs::path PlaySession::AutoStatePath() const { return staging_ / state_name_; }
bool PlaySession::Prepare(const std::string& db_path, const EffectiveLaunch& launch,
                          PlayMode mode, std::vector<std::string>& argv, std::string& error) {
  if (launch.info.launch_type != "retroarch") {
    if (mode != PlayMode::Fresh) { error = "This application cannot resume"; return false; }
    return true;
  }
  if (mode != PlayMode::Fresh && !HasContinueSave(db_path, launch, mode == PlayMode::Backup)) {
    error = "Resume save unavailable for this game/core";
    return false;
  }
  directory_ = ContinueDirectory(db_path, launch);
  std::error_code ec;
  fs::create_directories(directory_, ec);
  if (ec) { error = ec.message(); return false; }
  std::string pattern = (directory_ / "run-XXXXXX").string();
  if (!::mkdtemp(pattern.data())) { error = "Cannot create save staging directory"; return false; }
  staging_ = pattern;
  state_name_ = fs::path(launch.info.rom_path).stem().string() + ".state.auto";
  std::ifstream name_file(directory_ / "state-name");
  std::string saved_name;
  if (std::getline(name_file, saved_name)) {
    if (saved_name.empty() || fs::path(saved_name).filename() != saved_name ||
        !saved_name.ends_with(".state.auto")) { error = "Invalid resume filename"; return false; }
    state_name_ = saved_name;
  }
  const auto manual = directory_ / "manual";
  if (fs::is_directory(manual, ec)) {
    for (fs::directory_iterator it(manual, ec), end; !ec && it != end; it.increment(ec)) {
      if (ManualStateName(it->path().filename().string()) && NonemptyFile(it->path()))
        fs::copy_file(it->path(), staging_ / it->path().filename(), fs::copy_options::overwrite_existing, ec);
    }
    if (ec) { error = "Cannot restore manual save slots: " + ec.message(); return false; }
  }
  ec.clear();
  if (mode != PlayMode::Fresh) {
    fs::copy_file(directory_ / (mode == PlayMode::Backup ? "previous.auto" : "current.auto"), AutoStatePath(), ec);
    if (ec) { error = ec.message(); return false; }
    // Set a known old timestamp so an unchanged input is never reported as saved.
    fs::last_write_time(AutoStatePath(), fs::file_time_type::clock::now() - std::chrono::hours(24), ec);
    if (ec) { error = ec.message(); return false; }
    initial_write_ = fs::last_write_time(AutoStatePath(), ec);
    if (ec) { error = ec.message(); return false; }
    seeded_ = true;
  }
  std::string config = "savestate_auto_save = \"true\"\nsavestate_auto_load = \"";
  config += mode == PlayMode::Fresh ? "false" : "true";
  config += "\"\nsavestate_auto_index = \"false\"\nconfig_save_on_exit = \"false\"\n";
  // -S <file> is redirected by modern RetroArch's directory handling. Use an
  // explicit directory and retain the emitted basename (also handles archives).
  config += "sort_savestates_enable = \"false\"\nsort_savestates_by_content_enable = \"false\"\n";
  config += "savestates_in_content_dir = \"false\"\nauto_overrides_enable = \"false\"\n";
  std::ostringstream location;
  location << "savestate_directory = " << std::quoted(staging_.string()) << '\n';
  // A larger queue delays sound. Keep it opt-in and scoped to this session.
  if (const char* ms = std::getenv("GAMEBIRD_N64_FAST_AUDIO_MS");
      ms && std::string_view(ms) == "144" && launch.environment.contains("GAMEBIRD_N64_SHADER_KEYS") &&
      IdentifyCartridge(launch.info.rom_path) == Cartridge::ExtremeG) {
    config += "audio_latency = \"144\"\n";
  }
  const auto& system = launch.info.system_id;
  const bool cartridge = system == "gb" || system == "gbc" || system == "gba" ||
                         system == "nes" || system == "genesis";
  if (cartridge || launch.environment.contains("GAMEBIRD_N64_SHADER_KEYS") || launch.core_source == kSpiMode) {
    // Battery saves survive core upgrades. Keep matching filenames on different
    // systems separate, and keep the experimental N64 saves isolated as before.
    const auto sram = cartridge ? DataDirectory(db_path) / "saves" / system : directory_ / "sram";
    fs::create_directories(sram, ec);
    if (ec) { error = ec.message(); return false; }
    location << "savefile_directory = " << std::quoted(sram.string()) << '\n'
             << "savefiles_in_content_dir = \"false\"\nsort_savefiles_enable = \"false\"\n"
             << "sort_savefiles_by_content_enable = \"false\"\n";
  }
  config += location.str();
  if (!AtomicText(staging_ / "session.cfg", config, error)) return false;
  std::vector<std::string> clean;
  for (std::size_t i = 0; i < argv.size(); ++i) {
    if ((argv[i] == "--savestate" || argv[i] == "-S") && i + 1 < argv.size()) ++i;
    else if (!argv[i].starts_with("--savestate=") &&
             !(argv[i].starts_with("-S") && argv[i].size() > 2)) clean.push_back(argv[i]);
  }
  argv = std::move(clean);
  AppendRetroArchConfig(argv, (staging_ / "session.cfg").string());
  return true;
}
bool PlaySession::Finish(bool clean_exit, std::string& status) {
  if (staging_.empty()) { status = clean_exit ? "Returned to menu" : "Game exited with an error"; return false; }
  if (!clean_exit) { status = "Game interrupted; previous save kept"; return false; }
  std::error_code ec;
  // Keep numbered quick-save slots made in the RetroArch menu across sessions.
  // These are independent of the current/previous automatic Continue states.
  for (fs::directory_iterator it(staging_, ec), end; !ec && it != end; it.increment(ec)) {
    if (!ManualStateName(it->path().filename().string()) || !NonemptyFile(it->path())) continue;
    fs::create_directories(directory_ / "manual", ec);
    std::string error;
    if (ec || !AtomicCopy(it->path(), directory_ / "manual" / it->path().filename(), error)) {
      status = "Manual save failed; previous kept";
      return false;
    }
  }
  if (ec) { status = "Cannot read saves; previous kept"; return false; }
  fs::path output;
  for (fs::directory_iterator it(staging_, ec), end; !ec && it != end; it.increment(ec)) {
    if (!it->path().filename().string().ends_with(".state.auto") || !NonemptyFile(it->path())) continue;
    if (seeded_ && it->path() == AutoStatePath() && fs::last_write_time(it->path(), ec) == initial_write_) continue;
    if (!output.empty()) { status = "Ambiguous save; previous kept"; return false; }
    output = it->path();
  }
  if (ec || output.empty()) {
    status = "No new resume save; previous kept";
    return false;
  }
  if (NonemptyFile(directory_ / "current.auto") && output.filename() != state_name_) {
    status = "Save name changed; previous kept";
    return false;
  }
  std::string error;
  const auto current = directory_ / "current.auto";
  if (NonemptyFile(current) && !AtomicCopy(current, directory_ / "previous.auto", error)) {
    status = "Save backup failed; previous kept";
    return false;
  }
  if (!AtomicText(directory_ / "state-name", output.filename().string() + "\n", error) ||
      !AtomicCopy(output, current, error)) {
    status = "Resume save failed; previous kept";
    return false;
  }
  status = "Progress saved - ready to resume";
  return true;
}
}  // namespace gb::core
