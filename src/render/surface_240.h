#pragma once

#include <cstdint>
#include <vector>

namespace gb::render {

struct Rect {
  int x;
  int y;
  int w;
  int h;
};

constexpr int kSurfaceWidth = 240;
constexpr int kSurfaceHeight = 240;

constexpr std::uint16_t Rgb565(const std::uint8_t r,
                               const std::uint8_t g,
                               const std::uint8_t b) {
  return static_cast<std::uint16_t>(((r & 0xF8u) << 8) | ((g & 0xFCu) << 3) |
                                    ((b & 0xF8u) >> 3));
}

// Interpolate each RGB565 channel independently. Amount ranges from 0 to 256.
constexpr std::uint16_t Mix565(std::uint16_t from, std::uint16_t to, int amount) {
  const auto mix = [&](int mask) {
    return (((from & mask) * (256 - amount) + (to & mask) * amount + (mask & -mask) * 128)
            >> 8) & mask;
  };
  return static_cast<std::uint16_t>(mix(0xf800) | mix(0x07e0) | mix(0x001f));
}

class Surface240 {
 public:
  Surface240();

  [[nodiscard]] int Width() const;
  [[nodiscard]] int Height() const;

  [[nodiscard]] const std::uint16_t* Pixels() const;
  [[nodiscard]] std::uint16_t* Pixels();

  void Clear(std::uint16_t color);
  // Limit row drawing to a viewport while a list scrolls between items.
  void ClipRows(int first = 0, int end = kSurfaceHeight);
  void FillRect(int x, int y, int w, int h, std::uint16_t color);
  void StrokeRect(int x, int y, int w, int h, std::uint16_t color);
  void BlitScaled(const std::uint16_t* source,
                  int source_width,
                  int source_height,
                  int x,
                  int y,
                  int width,
                  int height,
                  const std::uint8_t* alpha = nullptr);

  void ClearDirtyRects();
  [[nodiscard]] const std::vector<Rect>& DirtyRects() const;

 private:
  void MarkDirty(int x, int y, int w, int h);

  int first_row_ = 0;
  int end_row_ = kSurfaceHeight;
  std::vector<std::uint16_t> pixels_;
  std::vector<Rect> dirty_rects_;
};

}  // namespace gb::render
