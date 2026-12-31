#include "platform/console.h"

#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <iostream>
#include <pty.h>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using namespace gb::platform::console;

enum class Scenario { Missing, Exit, Unplug };

bool Session(Scenario scenario) {
  int master = -1;
  const auto pid = forkpty(&master, nullptr, nullptr, nullptr);
  if (pid < 0) return false;
  if (!pid) {
    alarm(8);
    const auto start = Clock::now();
    const bool ok = RunSession(STDIN_FILENO, [&] {
      return scenario == Scenario::Exit ||
             (scenario == Scenario::Unplug && Clock::now() - start < 1500ms);
    });
    const auto elapsed = Clock::now() - start;
    const bool timing = scenario == Scenario::Missing ? !ok && elapsed < 1s :
        ok && elapsed >= 1400ms && elapsed < 6s;
    _exit(timing && tcgetpgrp(STDIN_FILENO) == getpgrp() ? 0 : 1);
  }
  fcntl(master, F_SETFL, O_NONBLOCK);
  std::string output;
  const auto start = Clock::now();
  int status = 0;
  bool sent = false;
  while (true) {
    char buf[512];
    const auto n = read(master, buf, sizeof(buf));
    if (n > 0) output.append(buf, n);
    if (waitpid(pid, &status, WNOHANG) != 0) break;
    if (!sent && output.find("Type exit") != std::string::npos &&
        (scenario == Scenario::Unplug || Clock::now() - start >= 1600ms)) {
      const std::string input = scenario == Scenario::Unplug ? "sleep 30\n" :
          "printf 'alive-%d\\n' 17\nexit\n";
      sent = write(master, input.data(), input.size()) == static_cast<ssize_t>(input.size());
    }
    std::this_thread::sleep_for(25ms);
  }
  close(master);
  if (!WIFEXITED(status) || WEXITSTATUS(status)) return false;
  if (scenario == Scenario::Missing) return output.empty();
  return sent && (scenario != Scenario::Exit || output.find("alive-17") != std::string::npos);
}
}  // namespace

int main() {
  constexpr auto usb = "/sys/devices/platform/usb1/1-1/0003:1234:9876.0001/input/input0";
  constexpr auto bt = "/sys/devices/virtual/misc/uhid/0005:1234:9876.0002/input/input1";
  std::bitset<KEY_CNT> keys;
  for (int code = KEY_ESC; code <= KEY_SPACE; ++code) keys.set(code);
  if (!IsKeyboard(BUS_USB, usb, "", keys) ||
      !IsKeyboard(BUS_BLUETOOTH, bt, "01:02:03:04:05:06", keys) ||
      IsKeyboard(BUS_BLUETOOTH, bt, "", keys) ||
      IsKeyboard(BUS_USB, "/sys/devices/virtual/input/input10", "", keys) ||
      IsKeyboard(BUS_VIRTUAL, usb, "", keys) || IsKeyboard(BUS_HOST, usb, "", keys) ||
      IsKeyboard(BUS_USB, usb, "", keys.set(BTN_GAMEPAD))) return 1;
  keys.reset();
  keys.set(KEY_UP).set(KEY_DOWN).set(KEY_LEFT).set(KEY_RIGHT).set(KEY_ENTER);
  if (IsKeyboard(BUS_USB, usb, "", keys)) return 1;
  if (!getuid()) {
    if (RunSession(STDIN_FILENO, [] { return true; })) return 1;
    std::cout << "Root rejected. Interactive tests require a normal user.\n";
    return 0;
  }
  for (auto scenario : {Scenario::Missing, Scenario::Exit, Scenario::Unplug}) {
    if (!Session(scenario)) {
      std::cerr << "Failed console session " << static_cast<int>(scenario) << '\n';
      return 1;
    }
  }
  std::cout << "Console device, fallback, timed hold, explicit exit and unplug checks passed.\n";
}
