#pragma once

#include <charconv>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

namespace gb::hud {

struct GameProcess {
  pid_t pid = 0;
  bool retroarch = false;
};

// gblaunch waits for its child, including native games with arbitrary names.
// Match the full comm line so a similarly named process cannot receive SIGTERM.
inline GameProcess ReadGameProcess(const std::string& proc, pid_t pid) {
  const int fd = open((proc + "/" + std::to_string(pid) + "/comm").c_str(),
                      O_RDONLY | O_CLOEXEC);
  if (fd < 0) return {};
  char buffer[sizeof("retroarch\n")];
  const auto length = read(fd, buffer, sizeof(buffer));
  close(fd);
  if (length <= 0) return {};
  const std::string_view name(buffer, length);
  if (name == "retroarch\n") return {pid, true};
  if (name == "gblaunch\n") return {pid, false};
  return {};
}

struct GameProcesses {
  std::vector<pid_t> emulators;
  pid_t launcher = 0;
};

inline GameProcesses ScanGames(const std::string& proc) {
  GameProcesses result;
  auto* dir = opendir(proc.c_str());
  if (!dir) return result;
  while (auto* entry = readdir(dir)) {
    const char* first = entry->d_name;
    const char* end = first + std::strlen(first);
    pid_t pid = 0;
    const auto parsed = std::from_chars(first, end, pid);
    if (parsed.ec != std::errc{} || parsed.ptr != end || pid <= 0) continue;
    const auto game = ReadGameProcess(proc, pid);
    if (game.retroarch) result.emulators.push_back(pid);
    else if (game.pid) result.launcher = pid;
  }
  closedir(dir);
  return result;
}

inline GameProcess FindGame(const std::string& proc, pid_t previous) {
  // A launcher can still be starting RetroArch. Only cache the emulator.
  if (previous > 0 && ReadGameProcess(proc, previous).retroarch) return {previous, true};
  const auto games = ScanGames(proc);
  if (!games.emulators.empty()) return {games.emulators.front(), true};
  return {games.launcher, false};
}

}  // namespace gb::hud
