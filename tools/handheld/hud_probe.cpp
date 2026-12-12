// Built in a temporary directory by services.py.
#include <cstdio>
#include <ctime>
#include <fstream>
#include <unistd.h>

#ifdef BASELINE
#define main UnusedEntry
#include "before-hud.cpp"
#undef main
#else
#include "retroarch_process.h"
#endif

int main() {
  for (bool active : {false, true}) {
    std::ofstream("processes/151/comm") << (active ? "retroarch" : "other") << '\n';
    pid_t current = 0;
    double total = 0;
    for (int i = 0; i < 32; ++i) {
      usleep(40000);
      const auto start = std::clock();
#ifdef BASELINE
      current = RetroArchRunning();
#else
      current = gb::hud::FindRetroArch("processes", current);
#endif
      if (i) total += (std::clock() - start) * 1000.0 / CLOCKS_PER_SEC;
      if ((current != 0) != active) return 1;
    }
    std::printf("HUD %s %.4f ms/check\n", active ? "active" : "idle", total / 31);
  }
}
