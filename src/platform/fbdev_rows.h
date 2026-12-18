#pragma once

#include <cstdint>
#include <cstring>

#include "render/surface_240.h"

namespace gb::platform {

// The SPI fbdev driver tracks written pages. Redrawing the background in
// Surface240 makes the whole canvas dirty even when only a selection moved.
// Compare against the actual mapping so another writer cannot stale a cache.
inline void CopyRgb565Rows(const render::Surface240& surface, render::Rect rect,
                           std::uint8_t* origin, int stride, bool compare) {
  const auto bytes = static_cast<std::size_t>(rect.w) * sizeof(std::uint16_t);
  for (int y = rect.y; y < rect.y + rect.h; ++y) {
    const auto* src = surface.Pixels() + y * surface.Width() + rect.x;
    auto* dst = origin + y * stride + rect.x * sizeof(std::uint16_t);
    if (!compare || std::memcmp(dst, src, bytes) != 0) {
      std::memcpy(dst, src, bytes);
    }
  }
}

}  // namespace gb::platform
