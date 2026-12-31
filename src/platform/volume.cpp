#include "platform/volume.h"

#include <charconv>
#include <cstdlib>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include <fcntl.h>
#include <unistd.h>

#include "core/logging.h"
#include "core/time.h"
#include "platform/proc.h"

namespace gb::platform {
namespace {
namespace fs = std::filesystem;

int ParsePercent(std::string_view text) {
  if (text.empty() || text.size() > 3 || text.front() == '-') return -1;
  int value = -1;
  const auto end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  return result.ec == std::errc{} && result.ptr == end && value >= 0 && value <= 100
             ? value : -1;
}

int Mixer(const std::string& amount = {}) {
  std::vector<std::string> args{"timeout", "1s", "amixer", "-M", "-c", "0",
                                amount.empty() ? "sget" : "sset", "PCM"};
  if (!amount.empty()) args.push_back(amount);
  const auto result = RunProcessCapture(args);
  if (!result.process.launched || result.process.exit_code != 0) return -1;
  const auto end = result.output.find("%]");
  if (end == std::string::npos) return -1;
  const auto start = result.output.rfind('[', end);
  if (start == std::string::npos) return -1;
  return ParsePercent(std::string_view(result.output).substr(start + 1, end - start - 1));
}

int SavedPercent(const fs::path& file) {
  std::ifstream input(file);
  char bytes[5];
  input.read(bytes, sizeof(bytes));
  if (!input.eof()) return -1;
  std::string_view line(bytes, input.gcount());
  if (line.ends_with('\n')) line.remove_suffix(1);
  return ParsePercent(line);
}

// The power switch can cut power without giving either process a shutdown hook.
bool SavePercent(const fs::path& file, int percent) {
  if (SavedPercent(file) == percent) return true;
  const auto dir = file.has_parent_path() ? file.parent_path() : fs::path(".");
  std::error_code ec;
  fs::create_directories(dir, ec);
  if (ec) return false;
  auto temp = file.string() + ".XXXXXX";
  const std::string text = std::to_string(percent) + "\n";
  const int fd = ::mkstemp(temp.data());
  if (fd < 0) return false;
  const bool written = ::write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size())
                       && ::fsync(fd) == 0;
  if (::close(fd) != 0 || !written || ::rename(temp.c_str(), file.c_str()) != 0) {
    ::unlink(temp.c_str());
    return false;
  }
  const int parent = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (parent < 0) return false;
  const bool synced = ::fsync(parent) == 0;
  ::close(parent);
  return synced;
}
}  // namespace

int ReadPcmVolume() { return Mixer(); }

int AdjustPcmVolume(bool up, const fs::path& state_file) {
  const int percent = Mixer(up ? "5%+" : "5%-");
  if (percent >= 0 && !state_file.empty() && !SavePercent(state_file, percent)) {
    core::Log(core::LogLevel::Warn, "Could not save volume to " + state_file.string());
  }
  return percent;
}

bool RestorePcmVolume(const fs::path& state_file) {
  const int percent = SavedPercent(state_file);
  return Mixer(std::to_string(percent < 0 ? 90 : percent) + "%") >= 0;
}

std::future<void> WaitForAudioOutput() {
  const char* runtime = std::getenv("XDG_RUNTIME_DIR");
  if (!runtime || ::access((fs::path(runtime) / "pulse/native").c_str(), F_OK) != 0) {
    return {};
  }
  // The socket is up before WirePlumber has applied the speaker route.
  // Ignore the temporary dummy sink and keep the menu responsive meanwhile.
  return std::async(std::launch::async, [] {
    const auto deadline = core::NowMs() + 10000;
    do {
      const auto result = RunProcessCapture({"timeout", "1s", "pactl", "list", "short", "sinks"});
      if (result.process.exit_code == 127) return;  // pactl is optional.
      if (result.process.exit_code == 0 &&
          result.output.find("alsa_output.") != std::string::npos) return;
      core::SleepMs(500);
    } while (core::NowMs() < deadline);
  });
}

}  // namespace gb::platform
