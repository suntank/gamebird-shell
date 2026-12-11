#include <algorithm>
#include "ui/widgets/text.h"

#include <array>
#include <cctype>

namespace gb::ui::widgets {

namespace {

using Glyph = std::array<std::uint8_t, 7>;

const Glyph& LookupGlyph(const char c, const bool preserve_case = false) {
  static const Glyph blank = {0, 0, 0, 0, 0, 0, 0};
  static const Glyph unknown = {0x1E, 0x11, 0x02, 0x04, 0x00, 0x04, 0x00};
  static constexpr Glyph lowercase[] = {
      {0, 0, 14, 1, 15, 17, 15},     // a
      {16, 16, 22, 25, 17, 17, 30},  // b
      {0, 0, 14, 17, 16, 17, 14},    // c
      {1, 1, 13, 19, 17, 17, 15},    // d
      {0, 0, 14, 17, 31, 16, 14},    // e
      {6, 9, 8, 28, 8, 8, 8},        // f
      {0, 0, 15, 17, 15, 1, 14},     // g
      {16, 16, 22, 25, 17, 17, 17},  // h
      {4, 0, 12, 4, 4, 4, 14},       // i
      {2, 0, 6, 2, 2, 18, 12},       // j
      {16, 16, 18, 20, 24, 20, 18},  // k
      {12, 4, 4, 4, 4, 4, 14},       // l
      {0, 0, 26, 21, 21, 21, 21},    // m
      {0, 0, 22, 25, 17, 17, 17},    // n
      {0, 0, 14, 17, 17, 17, 14},    // o
      {0, 0, 30, 17, 30, 16, 16},    // p
      {0, 0, 15, 17, 15, 1, 1},      // q
      {0, 0, 22, 25, 16, 16, 16},    // r
      {0, 0, 15, 16, 14, 1, 30},     // s
      {8, 8, 28, 8, 8, 9, 6},        // t
      {0, 0, 17, 17, 17, 19, 13},    // u
      {0, 0, 17, 17, 17, 10, 4},     // v
      {0, 0, 17, 17, 21, 21, 10},    // w
      {0, 0, 17, 10, 4, 10, 17},     // x
      {0, 0, 17, 17, 15, 1, 14},     // y
      {0, 0, 31, 2, 4, 8, 31},       // z
  };

  if (preserve_case && c >= 'a' && c <= 'z') return lowercase[c - 'a'];

  switch (static_cast<char>(std::toupper(static_cast<unsigned char>(c)))) {
    case 'A': {
      static const Glyph g = {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
      return g;
    }
    case 'B': {
      static const Glyph g = {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E};
      return g;
    }
    case 'C': {
      static const Glyph g = {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
      return g;
    }
    case 'D': {
      static const Glyph g = {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C};
      return g;
    }
    case 'E': {
      static const Glyph g = {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
      return g;
    }
    case 'F': {
      static const Glyph g = {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10};
      return g;
    }
    case 'G': {
      static const Glyph g = {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F};
      return g;
    }
    case 'H': {
      static const Glyph g = {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
      return g;
    }
    case 'I': {
      static const Glyph g = {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1F};
      return g;
    }
    case 'J': {
      static const Glyph g = {0x1F, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C};
      return g;
    }
    case 'K': {
      static const Glyph g = {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11};
      return g;
    }
    case 'L': {
      static const Glyph g = {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F};
      return g;
    }
    case 'M': {
      static const Glyph g = {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11};
      return g;
    }
    case 'N': {
      static const Glyph g = {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11};
      return g;
    }
    case 'O': {
      static const Glyph g = {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
      return g;
    }
    case 'P': {
      static const Glyph g = {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10};
      return g;
    }
    case 'Q': {
      static const Glyph g = {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D};
      return g;
    }
    case 'R': {
      static const Glyph g = {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
      return g;
    }
    case 'S': {
      static const Glyph g = {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
      return g;
    }
    case 'T': {
      static const Glyph g = {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
      return g;
    }
    case 'U': {
      static const Glyph g = {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
      return g;
    }
    case 'V': {
      static const Glyph g = {0x11, 0x11, 0x11, 0x11, 0x0A, 0x0A, 0x04};
      return g;
    }
    case 'W': {
      static const Glyph g = {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A};
      return g;
    }
    case 'X': {
      static const Glyph g = {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11};
      return g;
    }
    case 'Y': {
      static const Glyph g = {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04};
      return g;
    }
    case 'Z': {
      static const Glyph g = {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F};
      return g;
    }
    case '0': {
      static const Glyph g = {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E};
      return g;
    }
    case '1': {
      static const Glyph g = {0x04, 0x0C, 0x14, 0x04, 0x04, 0x04, 0x1F};
      return g;
    }
    case '2': {
      static const Glyph g = {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F};
      return g;
    }
    case '3': {
      static const Glyph g = {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E};
      return g;
    }
    case '4': {
      static const Glyph g = {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02};
      return g;
    }
    case '5': {
      static const Glyph g = {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E};
      return g;
    }
    case '6': {
      static const Glyph g = {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E};
      return g;
    }
    case '7': {
      static const Glyph g = {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08};
      return g;
    }
    case '8': {
      static const Glyph g = {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E};
      return g;
    }
    case '9': {
      static const Glyph g = {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x1C};
      return g;
    }
    case ':': {
      static const Glyph g = {0x00, 0x04, 0x00, 0x00, 0x04, 0x00, 0x00};
      return g;
    }
    case ';': {
      static const Glyph g = {0x00, 0x04, 0x00, 0x00, 0x04, 0x04, 0x08};
      return g;
    }
    case '-': {
      static const Glyph g = {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
      return g;
    }
    case '=': {
      static const Glyph g = {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00};
      return g;
    }
    case '_': {
      static const Glyph g = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F};
      return g;
    }
    case '+': {
      static const Glyph g = {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00};
      return g;
    }
    case '*': {
      static const Glyph g = {0x00, 0x0A, 0x04, 0x1F, 0x04, 0x0A, 0x00};
      return g;
    }
    case '<': {
      static const Glyph g = {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02};
      return g;
    }
    case '>': {
      static const Glyph g = {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08};
      return g;
    }
    case '(': {
      static const Glyph g = {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02};
      return g;
    }
    case ')': {
      static const Glyph g = {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08};
      return g;
    }
    case '[': {
      static const Glyph g = {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E};
      return g;
    }
    case ']': {
      static const Glyph g = {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E};
      return g;
    }
    case '/': {
      static const Glyph g = {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10};
      return g;
    }
    case '\\': {
      static const Glyph g = {0x10, 0x10, 0x08, 0x04, 0x02, 0x01, 0x01};
      return g;
    }
    case '.': {
      static const Glyph g = {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C};
      return g;
    }
    case ',': {
      static const Glyph g = {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x08};
      return g;
    }
    case '%': {
      static const Glyph g = {0x19, 0x19, 0x2, 0x4, 0x8, 0x13, 0x13};
      return g;
    }
    case '!': {
      static const Glyph g = {0x4, 0x4, 0x4, 0x4, 0x4, 0x0, 0x4};
      return g;
    }
    case '@': {
      static const Glyph g = {0xe, 0x11, 0x17, 0x15, 0x17, 0x10, 0xe};
      return g;
    }
    case '#': {
      static const Glyph g = {0xa, 0x1f, 0xa, 0xa, 0x1f, 0xa, 0x0};
      return g;
    }
    case '$': {
      static const Glyph g = {0x4, 0xf, 0x14, 0xe, 0x5, 0x1e, 0x4};
      return g;
    }
    case '^': {
      static const Glyph g = {0x4, 0xa, 0x11, 0x0, 0x0, 0x0, 0x0};
      return g;
    }
    case '&': {
      static const Glyph g = {0xc, 0x12, 0x14, 0x8, 0x15, 0x12, 0xd};
      return g;
    }
    case '{': {
      static const Glyph g = {0x3, 0x4, 0x4, 0x8, 0x4, 0x4, 0x3};
      return g;
    }
    case '}': {
      static const Glyph g = {0x18, 0x4, 0x4, 0x2, 0x4, 0x4, 0x18};
      return g;
    }
    case '?': {
      static const Glyph g = {0xe, 0x11, 0x1, 0x2, 0x4, 0x0, 0x4};
      return g;
    }
    case '|': {
      static const Glyph g = {0x4, 0x4, 0x4, 0x4, 0x4, 0x4, 0x4};
      return g;
    }
    case '~': {
      static const Glyph g = {0x0, 0x0, 0x9, 0x16, 0x0, 0x0, 0x0};
      return g;
    }
    case '`': {
      static const Glyph g = {0x8, 0x4, 0x0, 0x0, 0x0, 0x0, 0x0};
      return g;
    }
    case '\'': {
      static const Glyph g = {0x4, 0x4, 0x8, 0x0, 0x0, 0x0, 0x0};
      return g;
    }
    case '"': {
      static const Glyph g = {0xa, 0xa, 0x0, 0x0, 0x0, 0x0, 0x0};
      return g;
    }
    case ' ': {
      return blank;
    }
    default:
      return unknown;
  }
}

}  // namespace

int MeasureTextWidth(const std::string_view text, const int scale) {
  return static_cast<int>(text.size()) * 6 * scale;
}

int MeasureReadableTextWidth(const std::string_view text) {
  return static_cast<int>(text.size()) * 9;
}

void DrawText(render::Surface240& surface,
              int x,
              const int y,
              const std::string_view text,
              const std::uint16_t color,
              const int scale,
              const bool preserve_case) {
  if (scale <= 0) return;
  const int available = std::max(0, (surface.Width() - x) / (6 * scale));
  const bool truncated = static_cast<int>(text.size()) > available;
  int index = 0;
  for (const char original : text) {
    if (index >= available) break;
    const char c = truncated && available >= 3 && index >= available - 3 ? '.' : original;
    ++index;
    const Glyph& glyph = LookupGlyph(c, preserve_case);
    for (int row = 0; row < 7; ++row) {
      for (int col = 0; col < 5; ++col) {
        if ((glyph[row] >> (4 - col)) & 1) {
          surface.FillRect(x + col * scale, y + row * scale, scale, scale, color);
        }
      }
    }
    x += 6 * scale;
  }
}

void DrawReadableText(render::Surface240& surface,
                      int x,
                      const int y,
                      const std::string_view text,
                      const std::uint16_t color) {
  constexpr int advance = 9;
  constexpr int glyph_width = 8;
  constexpr int glyph_height = 11;
  const int available = std::max(0, (surface.Width() - x) / advance);
  const bool truncated = static_cast<int>(text.size()) > available;
  int index = 0;
  for (const char original : text) {
    if (index >= available) break;
    const char c = truncated && available >= 3 && index >= available - 3 ? '.' : original;
    ++index;
    const Glyph& glyph = LookupGlyph(c);
    for (int row = 0; row < 7; ++row) {
      const int top = row * glyph_height / 7;
      const int bottom = (row + 1) * glyph_height / 7;
      for (int col = 0; col < 5; ++col) {
        if ((glyph[row] >> (4 - col)) & 1) {
          const int left = col * glyph_width / 5;
          const int right = (col + 1) * glyph_width / 5;
          surface.FillRect(x + left, y + top, right - left, bottom - top, color);
        }
      }
    }
    x += advance;
  }
}

}  // namespace gb::ui::widgets
