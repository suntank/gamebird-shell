#include <atomic>
#include <csignal>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>

#include <arpa/inet.h>
#include <linux/input.h>
#include <sys/socket.h>
#include <unistd.h>

#include "core/time.h"
#include "platform/input_evdev.h"
#include "platform/volume.h"
#include "retroarch_process.h"

namespace {

std::atomic<bool> running{true};

void Stop(int) { running = false; }

void StopRetroArch() {
  // Always rediscover the targets before sending a signal.
  for (const auto pid : gb::hud::ScanGames("/proc").emulators) ::kill(pid, SIGTERM);
}

bool SendRetroArchCommand(const std::string& command) {
  const int fd = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return false;

  sockaddr_in address {};
  address.sin_family = AF_INET;
  address.sin_port = htons(55355);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  const std::string payload = command + "\n";
  const auto sent = ::sendto(fd, payload.data(), payload.size(), 0,
                             reinterpret_cast<sockaddr*>(&address), sizeof(address));
  ::close(fd);
  return sent == static_cast<ssize_t>(payload.size());
}

bool RuntimeOverlayIsCritical() {
  std::ifstream config("/tmp/gamebird-battery-overlay.cfg");
  std::string line;
  while (std::getline(config, line)) {
    if (line.find("battery-0.png") != std::string::npos ||
        line.find("battery-5.png") != std::string::npos) {
      return true;
    }
  }
  return false;
}

void AdjustGameVolume(bool up, bool retroarch) {
  // HDMI uses a separate audio device. Keep RetroArch's software controls
  // there, and as a fallback on systems without the handheld PCM mixer.
  if (::access("/run/gamebird-tv-mode", F_OK) != 0) {
    // The service runs from /, with gbhud installed in the shell's build/.
    std::error_code ec;
    const auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    const auto file = exe.parent_path().parent_path() / "data" / "volume";
    const int percent = gb::platform::AdjustPcmVolume(up, file);
    if (percent >= 0) {
      if (retroarch) SendRetroArchCommand("SHOW_MSG Volume " + std::to_string(percent) + "%");
      return;
    }
  }
  if (retroarch) SendRetroArchCommand(up ? "VOLUME_UP" : "VOLUME_DOWN");
}

void SetOverlayVisible(bool& visible, const bool desired) {
  if (visible == desired) return;
  // The runtime overlay always has exactly two pages: hidden and one fixed
  // battery image. One command is therefore an unambiguous show/hide toggle.
  if (SendRetroArchCommand("OVERLAY_NEXT")) visible = desired;
}

}  // namespace

int main() {
  std::signal(SIGINT, Stop);
  std::signal(SIGTERM, Stop);

  gb::platform::EvdevInput input;
  // Observe only; gbshell and RetroArch remain the owners of controller input.
  input.Init("auto", false);

  std::set<std::string> start_devices;
  std::set<std::string> select_devices;
  std::uint64_t start_hold_started_ms = 0;
  std::uint64_t last_volume_adjust_ms = 0;
  std::uint64_t last_process_check_ms = 0;
  gb::hud::GameProcess game;
  bool overlay_visible = false;
  bool critical_overlay = false;

  while (running) {
    gb::platform::InputFrame frame;
    input.WaitAndPoll(frame, 100);
    const auto now = gb::core::NowMs();

    // Check the first input after the shell releases its grabs immediately.
    if (last_process_check_ms == 0 || now - last_process_check_ms >= 1000 ||
        (!game.pid && !frame.events.empty())) {
      const auto previous = game;
      game = gb::hud::FindGame("/proc", previous.pid);
      last_process_check_ms = now;
      if (previous.pid && previous.pid != game.pid) {
        start_devices.clear();
        select_devices.clear();
        start_hold_started_ms = 0;
        last_volume_adjust_ms = 0;
        overlay_visible = false;
        critical_overlay = false;
      }
      if (game.retroarch && previous.pid != game.pid) {
        // RetroArch always loads overlay page zero (hidden) for a new process.
        overlay_visible = false;
        critical_overlay = RuntimeOverlayIsCritical();
      }
    }

    if (!game.pid) continue;
    const bool retroarch_active = game.retroarch;
    for (const auto& event : frame.events) {
      if (!event.mapped_button) {
        continue;
      }
      if (event.button == gb::platform::Button::Start && event.raw_type == EV_KEY) {
        if (event.raw_value > 0) {
          if (start_devices.empty()) start_hold_started_ms = now;
          start_devices.insert(event.device_path);
        } else {
          start_devices.erase(event.device_path);
          if (start_devices.empty()) start_hold_started_ms = 0;
        }
        if (retroarch_active && !start_devices.empty() && !select_devices.empty()) {
          StopRetroArch();
        }
        continue;
      }
      if (event.button == gb::platform::Button::Select && event.raw_type == EV_KEY) {
        if (event.raw_value > 0) {
          select_devices.insert(event.device_path);
        } else {
          select_devices.erase(event.device_path);
        }
        if (retroarch_active && !start_devices.empty() && !select_devices.empty()) {
          StopRetroArch();
        }
        continue;
      }

      const bool direction_press =
          (event.raw_type == EV_KEY && event.raw_value > 0) ||
          (event.raw_type == EV_ABS && event.raw_value != 0);
      const bool volume_up = event.button == gb::platform::Button::Up ||
                             event.button == gb::platform::Button::LeftStickUp ||
                             event.button == gb::platform::Button::RightStickUp;
      const bool volume_down = event.button == gb::platform::Button::Down ||
                               event.button == gb::platform::Button::LeftStickDown ||
                               event.button == gb::platform::Button::RightStickDown;
      if (start_devices.contains(event.device_path) && direction_press &&
          (volume_up || volume_down) &&
          (last_volume_adjust_ms == 0 || now - last_volume_adjust_ms >= 140)) {
        AdjustGameVolume(volume_up, retroarch_active);
        last_volume_adjust_ms = now;
      }
    }

    if (retroarch_active) {
      const bool flash_on = !critical_overlay || ((now / 400) % 2 == 0);
      constexpr std::uint64_t kBatteryHoldDelayMs = 1000;
      const bool held_long_enough = !start_devices.empty() &&
                                    start_hold_started_ms != 0 &&
                                    now - start_hold_started_ms >=
                                        kBatteryHoldDelayMs;
      const bool show = held_long_enough || (critical_overlay && flash_on);
      SetOverlayVisible(overlay_visible, show);
    }
  }

  input.Shutdown();
  return 0;
}
