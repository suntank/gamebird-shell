// Invoked by panel.py with the checked, saved framebuffer on standard input.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <thread>
#include <vector>
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>
#include <zlib.h>

#include "platform/fbdev_rows.h"
#include "ui/menu_motion.h"
#include "ui/screens/home.h"

int main(int argc, char** argv) {
  using namespace gb;
  using namespace std::chrono;
  using Clock = steady_clock;
  constexpr int bytes = 240 * 240 * 2;
  render::Surface240 surface;
  const auto theme = render::DefaultTheme();
  ui::UIState state;
  if (argc == 2 && std::string_view(argv[1]) == "--first-draw") {
    const auto start = Clock::now();
    ui::screens::DrawHome(surface, state, theme);
    const auto elapsed = duration_cast<microseconds>(Clock::now() - start).count();
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    std::printf("home_us=%lld peak_kib=%ld crc32=%08lx\n", static_cast<long long>(elapsed),
                usage.ru_maxrss, crc32(0, reinterpret_cast<const Bytef*>(surface.Pixels()), bytes));
    return 0;
  }
  if (argc != 3) return 2;
  const std::string_view mode(argv[1]), scene(argv[2]);
  if ((mode != "full" && mode != "rows") ||
      (scene != "home" && scene != "browser")) return 2;
  auto* fb = static_cast<std::uint8_t*>(
      mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, STDIN_FILENO, 0));
  if (fb == MAP_FAILED) return 3;
  ui::MenuMotion motion;
  const std::vector<std::string> titles{"Alpine", "City", "Forest", "Island"};
  const auto draw = [&](const render::Theme& t) {
    surface.ClearDirtyRects();
    if (scene == "home") ui::screens::DrawHome(surface, state, t);
    else ui::screens::DrawGameBrowser(surface, t, "GAMES", titles, state.home_selected, "", "");
    motion.Composite(surface);
  };
  draw(theme);
  constexpr render::Rect full{0, 0, 240, 240};
  platform::CopyRgb565Rows(surface, full, fb, 480, false);
  std::this_thread::sleep_for(milliseconds(200));

  std::vector<long> times;
  int late = 0;
  auto due = Clock::now();
  for (int next : {1, 2, 3, 2, 1, 0}) {
    using Effect = ui::MenuMotion::Effect;
    const auto effect = scene == "home" ? Effect::Focus :
        next > state.home_selected ? Effect::Down : Effect::Up;
    motion.Start(effect, state.home_selected, 0, surface);
    state.home_selected = next;
    for (int ms = 0; ms <= 225; ms += 25) {
      std::this_thread::sleep_until(due);
      draw(motion.Frame(theme, ms));
      const auto start = Clock::now();
      platform::CopyRgb565Rows(surface, full, fb, 480, mode == "rows");
      const auto end = Clock::now();
      times.push_back(duration_cast<microseconds>(end - start).count());
      due += milliseconds(25);
      if (end > due) ++late;
      if (std::memcmp(fb, surface.Pixels(), bytes) != 0) return 4;
    }
  }
  std::sort(times.begin(), times.end());
  std::printf("%s %s frames=%zu p50_us=%ld p95_us=%ld late=%d ", argv[1], argv[2],
              times.size(), times[times.size()/2], times[times.size()*95/100-1], late);
  munmap(fb, bytes);
}
