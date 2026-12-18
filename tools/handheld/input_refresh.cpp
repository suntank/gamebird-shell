// Time a passive evdev observer. Never grab a device or read its events.
#include <chrono>
#include <cstdio>
#include <thread>

#include "platform/input_evdev.h"

int main() {
  using namespace std::chrono;
  gb::platform::EvdevInput input;
  if (!input.Init("auto", false)) return 1;
  const auto initial = input.DevicePath();
  for (int i = 0; i < 8; ++i) {
    std::this_thread::sleep_for(milliseconds(1050));
    const auto start = steady_clock::now();
    if (!input.RefreshDevices() || input.DevicePath() != initial) return 2;
    const auto us = duration_cast<microseconds>(steady_clock::now() - start);
    std::printf("refresh_us=%lld\n", static_cast<long long>(us.count()));
  }
}
