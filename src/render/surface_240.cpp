#include "render/surface_240.h"

#include <algorithm>

namespace gb::render {

Surface240::Surface240() : pixels_(kSurfaceWidth * kSurfaceHeight, 0) {}

int Surface240::Width() const { return kSurfaceWidth; }

int Surface240::Height() const { return kSurfaceHeight; }

const std::uint16_t* Surface240::Pixels() const { return pixels_.data(); }

std::uint16_t* Surface240::Pixels() { return pixels_.data(); }

void Surface240::Clear(const std::uint16_t color) {
  std::fill(pixels_.begin(), pixels_.end(), color);
  MarkDirty(0, 0, kSurfaceWidth, kSurfaceHeight);
}

void Surface240::ClipRows(int first, int end) {
  first_row_ = std::clamp(first, 0, kSurfaceHeight);
  end_row_ = std::clamp(end, first_row_, kSurfaceHeight);
}

void Surface240::FillRect(int x,
                          int y,
                          int w,
                          int h,
                          const std::uint16_t color) {
  if (w <= 0 || h <= 0) {
    return;
  }

  const int x0 = std::max(0, x);
  const int y0 = std::max(first_row_, y);
  const int x1 = std::min(kSurfaceWidth, x + w);
  const int y1 = std::min(end_row_, y + h);

  if (x0 >= x1 || y0 >= y1) {
    return;
  }

  for (int row = y0; row < y1; ++row) {
    auto* dst = &pixels_[row * kSurfaceWidth + x0];
    std::fill(dst, dst + (x1 - x0), color);
  }

  MarkDirty(x0, y0, x1 - x0, y1 - y0);
}

void Surface240::StrokeRect(const int x,
                            const int y,
                            const int w,
                            const int h,
                            const std::uint16_t color) {
  FillRect(x, y, w, 1, color);
  FillRect(x, y + h - 1, w, 1, color);
  FillRect(x, y, 1, h, color);
  FillRect(x + w - 1, y, 1, h, color);
}

void Surface240::BlitScaled(const std::uint16_t* source,
                            const int source_width,
                            const int source_height,
                            const int x,
                            const int y,
                            const int width,
                            const int height,
                            const std::uint8_t* alpha) {
  if (source == nullptr || source_width <= 0 || source_height <= 0 || width <= 0 ||
      height <= 0) {
    return;
  }
  const int x0 = std::max(0, x);
  const int y0 = std::max(first_row_, y);
  const int x1 = std::min(kSurfaceWidth, x + width);
  const int y1 = std::min(end_row_, y + height);
  if (x0 >= x1 || y0 >= y1) {
    return;
  }
  if (!alpha && y0 == 0 && y1 == kSurfaceHeight && x == 0 && y == 0 && width == kSurfaceWidth &&
      height == kSurfaceHeight && source_width == width && source_height == height) {
    std::copy_n(source, width * height, pixels_.begin());
    MarkDirty(0, 0, width, height);
    return;
  }
  for (int dst_y = y0; dst_y < y1; ++dst_y) {
    const int src_y = std::min(source_height - 1,
                               ((dst_y - y) * source_height) / height);
    for (int dst_x = x0; dst_x < x1; ++dst_x) {
      const int src_x = std::min(source_width - 1,
                                 ((dst_x - x) * source_width) / width);
      const auto index = src_y * source_width + src_x;
      auto& destination = pixels_[dst_y * kSurfaceWidth + dst_x];
      if (alpha == nullptr || alpha[index] == 255) {
        destination = source[index];
      } else if (alpha[index] != 0) {
        const auto blend = [&](const int shift, const int mask) {
          return ((((source[index] >> shift) & mask) * alpha[index] +
                   ((destination >> shift) & mask) * (255 - alpha[index]) + 127) / 255) << shift;
        };
        destination = static_cast<std::uint16_t>(blend(11, 31) | blend(5, 63) | blend(0, 31));
      }
    }
  }
  MarkDirty(x0, y0, x1 - x0, y1 - y0);
}

void Surface240::ClearDirtyRects() { dirty_rects_.clear(); }

const std::vector<Rect>& Surface240::DirtyRects() const { return dirty_rects_; }

void Surface240::MarkDirty(const int x, const int y, const int w, const int h) {
  // A full repaint already includes every subsequent glyph and sprite.
  if (w == kSurfaceWidth && h == kSurfaceHeight) dirty_rects_.clear();
  else if (!dirty_rects_.empty() && dirty_rects_.front().w == kSurfaceWidth &&
           dirty_rects_.front().h == kSurfaceHeight) return;
  dirty_rects_.push_back(Rect{x, y, w, h});
}

}  // namespace gb::render
