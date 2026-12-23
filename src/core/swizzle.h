#pragma once
#include <cstdint>

namespace pif {

// PICA200 textures are stored in 8x8 tiles, Morton (Z) order inside a tile,
// tiles row-major. Image row 0 is the first tile row; citro2d subtextures
// then use top = 1.0 for image row 0.
inline uint32_t morton_offset(uint32_t x, uint32_t y, uint32_t tex_width) {
  const uint32_t tile = ((y >> 3) * (tex_width >> 3) + (x >> 3)) << 6;
  const uint32_t in = (x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3);
  return tile + in;
}

// Smallest texture side (power of two, at least 8) that holds n pixels.
inline uint32_t texture_dim(uint32_t n) {
  uint32_t d = 8;
  while (d < n) d <<= 1;
  return d;
}

// src: RGBA8 bytes (r,g,b,a), row-major, src_w x src_h.
// dst: tex_w x tex_h u32 texels in GPU_RGBA8 layout (0xRRGGBBAA), tiled.
// tex_w/tex_h must be powers of two >= 8 and >= src dims. Area outside the
// source is cleared to transparent.
void swizzle_rgba8(uint32_t* dst, uint32_t tex_w, uint32_t tex_h, const uint8_t* src, uint32_t src_w,
                   uint32_t src_h);
// Same, for texture rows [y0, y1) only, so big uploads can be spread over frames.
void swizzle_rgba8_rows(uint32_t* dst, uint32_t tex_w, const uint8_t* src, uint32_t src_w, uint32_t src_h,
                        uint32_t y0, uint32_t y1);

}  // namespace pif
