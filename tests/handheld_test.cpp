#include <algorithm>
#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sys/mman.h>
#include <unistd.h>

#include "gbhud/retroarch_process.h"
#include "platform/fbdev_rows.h"
#include "platform/input_watch.h"
#include "render/image_cache.h"
#include "render/theme.h"
#include "render/wallpaper.h"

namespace fs = std::filesystem;
using namespace gb;

void TestInputWatch(const fs::path& root) {
  const auto devices = root / "input";
  platform::InputWatch watch;
  watch.Start(devices.c_str());
  assert(!watch.Unchanged());  // missing directory falls back to discovery
  fs::create_directory(devices);
  const auto event = devices / "event0";
  watch.Start(devices.c_str());
  assert(watch.Unchanged());
  std::ofstream(event).put('a');
  assert(!watch.Unchanged());
  watch.Start(devices.c_str());
  assert(std::ifstream(event).get() == 'a');
  assert(watch.Unchanged());  // ordinary input reads do not trigger probes
  fs::permissions(event, fs::perms::owner_read);
  assert(!watch.Unchanged());
  watch.Start(devices.c_str());
  fs::remove(event);
  std::ofstream(event).put('b');  // same device number reused between polls
  assert(!watch.Unchanged());
  watch.Start(devices.c_str());
  fs::rename(devices, root / "old-input");
  assert(!watch.Unchanged());
}

void TestRows() {
  render::Surface240 surface;
  surface.Clear(0xa55a);
  constexpr int stride = 496;
  std::vector<std::uint8_t> storage(stride * 242, 0);
  auto* origin = storage.data() + stride + 4;
  platform::CopyRgb565Rows(surface, {0, 0, 240, 240}, origin, stride, false);
  assert(!storage.front() && !storage.back());
  for (int y = 0; y < 240; ++y) {
    const auto* row = origin + stride * y;
    assert(!row[-1] && !row[480]);
    assert(!std::memcmp(row, surface.Pixels() + y * 240, 480));
  }
  // Cover the last pixel, a partial rectangle, and another writer on fbdev.
  surface.FillRect(236, 238, 4, 2, 0);
  origin[0] ^= 1;
  platform::CopyRgb565Rows(surface, {236, 238, 4, 2}, origin, stride, true);
  assert(origin[0] != origin[2] && origin[239 * stride + 478] == 0);
  platform::CopyRgb565Rows(surface, {0, 0, 240, 240}, origin, stride, true);
  assert(origin[0] == origin[2]);

  // Writing even one byte to an unchanged row would fault.
  const int page = getpagesize();
  auto* mapped = static_cast<std::uint8_t*>(mmap(nullptr, page * 2, PROT_READ | PROT_WRITE,
                                                 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
  assert(mapped != MAP_FAILED);
  surface.Clear(0);
  surface.FillRect(0, 1, 1, 1, 0xffff);
  assert(!mprotect(mapped, page, PROT_READ));
  platform::CopyRgb565Rows(surface, {0, 0, 240, 2}, mapped, page, true);
  assert(mapped[page] == 255);
  munmap(mapped, page * 2);
}

void TestHud(const fs::path& root) {
  auto comm = [&](const char* pid, const char* name) {
    fs::create_directories(root / pid);
    std::ofstream(root / pid / "comm") << name << '\n';
  };
  comm("self", "retroarch");
  comm("1", "retroarch-test");
  comm("0", "retroarch");
  comm("2foo", "retroarch");
  comm("3", "gblaunch-test");
  assert(!hud::FindGame(root, 0).pid);
  comm("10", "gblaunch");
  comm("11", "quake2");
  const auto native = hud::FindGame(root, 0);
  assert(native.pid == 10 && !native.retroarch);
  assert(hud::ScanGames(root).emulators.empty());
  comm("42", "retroarch");
  const auto emulator = hud::FindGame(root, native.pid);
  assert(emulator.pid == 42 && emulator.retroarch);
  comm("43", "retroarch");
  assert(hud::FindGame(root, 42).pid == 42);
  assert(hud::ScanGames(root).emulators.size() == 2);
  comm("42", "other");
  assert(hud::FindGame(root, 42).pid == 43);
  fs::remove(root / "43/comm");
  assert(hud::FindGame(root, 43).pid == 10);
  fs::remove(root / "10/comm");
  assert(!hud::FindGame(root, 10).pid);
}

void TestWallpaper(const fs::path& root) {
  if constexpr (std::endian::native != std::endian::little) return;
  const auto temp = root / "assets/ui/systemback.png";
  fs::create_directories(temp.parent_path());
  fs::copy_file("assets/ui/splash.png", temp);
  const auto size = fs::file_size(temp);
  render::ImageCache decoder;
  std::string error;
  const auto* original = decoder.LoadPng(temp, error);
  render::Wallpaper pixels;
  assert(original && original->pixels.size() == pixels.size());
  assert(!render::ReadWallpaper(temp, pixels));
  std::ranges::copy(original->pixels, pixels.begin());
  const auto checksum = render::WallpaperChecksum(temp, pixels);
  assert(checksum);
  const auto cache = root / "assets/ui/systemback.rgb565";
  {
    std::ofstream sidecar(cache, std::ios::binary);
    sidecar.write(reinterpret_cast<const char*>(pixels.data()), sizeof(pixels));
    sidecar.write(reinterpret_cast<const char*>(&*checksum), sizeof(*checksum));
  }
  pixels.fill(0);
  assert(render::ReadWallpaper(temp, pixels));
  assert(std::ranges::equal(pixels, original->pixels));
  std::ofstream(temp, std::ios::app).put('x');
  assert(!render::ReadWallpaper(temp, pixels));
  fs::resize_file(temp, size);
  std::fstream(cache, std::ios::in | std::ios::out | std::ios::binary)
      .put(static_cast<char>(pixels[0] ^ 1));
  assert(!render::ReadWallpaper(temp, pixels));
  // An invalid cache must still render the exact PNG through the shell.
  const auto cwd = fs::current_path();
  fs::current_path(root);
  render::Surface240 surface;
  render::DrawThemeBackground(surface, render::DefaultTheme());
  assert(std::equal(original->pixels.begin(), original->pixels.end(), surface.Pixels()));
  fs::current_path(cwd);
  fs::resize_file(cache, 1);
  assert(!render::ReadWallpaper(temp, pixels));
}

int main() {
  char temp[] = "/tmp/gamebird-handheld-XXXXXX";
  assert(mkdtemp(temp));
  TestRows();
  TestInputWatch(temp);
  TestHud(temp);
  TestWallpaper(temp);
  fs::remove_all(temp);
}
