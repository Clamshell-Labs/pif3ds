#include "core/swizzle.h"

namespace pif {

void swizzle_rgba8(uint32_t* dst, uint32_t tex_w, uint32_t tex_h, const uint8_t* src, uint32_t src_w,
                   uint32_t src_h) {
  swizzle_rgba8_rows(dst, tex_w, src, src_w, src_h, 0, tex_h);
}

void swizzle_rgba8_rows(uint32_t* dst, uint32_t tex_w, const uint8_t* src, uint32_t src_w, uint32_t src_h,
                        uint32_t y0, uint32_t y1) {
  for (uint32_t y = y0; y < y1; ++y) {
    for (uint32_t x = 0; x < tex_w; ++x) {
      uint32_t v = 0;
      if (x < src_w && y < src_h) {
        const uint8_t* p = src + (y * src_w + x) * 4;
        v = (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
            (static_cast<uint32_t>(p[2]) << 8) | p[3];
      }
      dst[morton_offset(x, y, tex_w)] = v;
    }
  }
}

}  // namespace pif
