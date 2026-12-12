#pragma once

#include <charconv>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <string>
#include <unistd.h>
#include <vector>

namespace gb::hud {

// /proc/<pid>/comm is a short name followed by a newline. Read one extra
// byte so that a longer name beginning with "retroarch" cannot match.
inline bool IsRetroArch(const std::string& proc, pid_t pid) {
  const int fd = open((proc + "/" + std::to_string(pid) + "/comm").c_str(),
                      O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  constexpr char name[] = "retroarch\n";
  char buffer[sizeof(name)];
  const auto length = read(fd, buffer, sizeof(buffer));
  close(fd);
  return length == sizeof(name) - 1 && std::memcmp(buffer, name, length) == 0;
}

inline std::vector<pid_t> RetroArchPids(const std::string& proc) {
  std::vector<pid_t> result;
  auto* dir = opendir(proc.c_str());
  if (!dir) return result;
  while (auto* entry = readdir(dir)) {
    const char* first = entry->d_name;
    const char* end = first + std::strlen(first);
    pid_t pid = 0;
    const auto parsed = std::from_chars(first, end, pid);
    if (parsed.ec == std::errc{} && parsed.ptr == end && pid > 0 &&
        IsRetroArch(proc, pid)) result.push_back(pid);
  }
  closedir(dir);
  return result;
}

inline pid_t FindRetroArch(const std::string& proc, pid_t previous) {
  if (previous > 0 && IsRetroArch(proc, previous)) return previous;
  const auto pids = RetroArchPids(proc);
  return pids.empty() ? 0 : pids.front();
}

}  // namespace gb::hud
