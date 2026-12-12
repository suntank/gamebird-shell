#include <algorithm>
#include <iostream>

#include "render/image_cache.h"
#include "render/wallpaper.h"

int main(int argc, char** argv) {
  using namespace gb::render;
  if (argc != 2 || std::endian::native != std::endian::little ||
      std::filesystem::path(argv[1]).extension() != ".png") {
    std::cerr << "Expected a source .png on a little-endian build host\n";
    return 1;
  }
  ImageCache cache(1);
  std::string error;
  const auto* source = cache.LoadPng(argv[1], error);
  if (!source || source->width != kSurfaceWidth || source->height != kSurfaceHeight) {
    std::cerr << "Expected a square wallpaper decoded to 240x240. " << error << '\n';
    return 1;
  }
  Wallpaper pixels;
  std::copy(source->pixels.begin(), source->pixels.end(), pixels.begin());
  const auto checksum = WallpaperChecksum(argv[1], pixels);
  if (!checksum) return 1;
  auto output = std::filesystem::path(argv[1]).replace_extension(".rgb565");
  std::ofstream file(output, std::ios::binary);
  file.write(reinterpret_cast<const char*>(pixels.data()), sizeof(pixels));
  file.write(reinterpret_cast<const char*>(&*checksum), sizeof(*checksum));
  file.close();
  return file ? 0 : 1;
}
