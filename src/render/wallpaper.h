#pragma once

#include <array>
#include <bit>
#include <filesystem>
#include <fstream>
#include <optional>
#include <zlib.h>

#include "render/surface_240.h"

namespace gb::render {

// The sidecar contains the renderer's exact little-endian 240x240 RGB565
// result followed by a CRC32 over the source PNG and then the pixels.
using Wallpaper = std::array<std::uint16_t, kSurfaceWidth * kSurfaceHeight>;

inline std::optional<std::uint32_t> WallpaperChecksum(
    const std::filesystem::path& png, const Wallpaper& pixels) {
  std::ifstream input(png, std::ios::binary);
  if (!input) return std::nullopt;
  std::array<char, 16384> buffer;
  uLong crc = 0;
  while (input) {
    input.read(buffer.data(), buffer.size());
    crc = crc32(crc, reinterpret_cast<const Bytef*>(buffer.data()), input.gcount());
  }
  if (!input.eof() || input.bad()) return std::nullopt;
  return crc32(crc, reinterpret_cast<const Bytef*>(pixels.data()), sizeof(pixels));
}

inline bool ReadWallpaper(const std::filesystem::path& png, Wallpaper& pixels) {
  if constexpr (std::endian::native != std::endian::little) return false;
  auto sidecar = png;
  std::ifstream cache(sidecar.replace_extension(".rgb565"), std::ios::binary);
  std::uint32_t checksum;
  return cache.read(reinterpret_cast<char*>(pixels.data()), sizeof(pixels)) &&
         cache.read(reinterpret_cast<char*>(&checksum), sizeof(checksum)) &&
         cache.peek() == EOF && WallpaperChecksum(png, pixels) == checksum;
}

}  // namespace gb::render
