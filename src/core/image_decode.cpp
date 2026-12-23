#include "core/image_decode.h"

#include <cstdlib>
#include <cstring>

#include "core/hue.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_FAILURE_STRINGS
#define STBI_MAX_DIMENSIONS 2048
#include "third_party/stb/stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace pif {

bool picture_size(const uint8_t* file, uint32_t size, int* w, int* h) {
  int channels;
  return stbi_info_from_memory(file, static_cast<int>(size), w, h, &channels) != 0;
}

void turn_hue(Picture* p, int degrees) {
  turn_hue_rgba(p->rgba.get(), static_cast<size_t>(p->w) * static_cast<size_t>(p->h), degrees);
}

void keep_every_other(Picture* pic) {
  const int w = pic->w, hw = (w + 1) / 2, hh = (pic->h + 1) / 2;
  uint8_t* px = pic->rgba.get();
  for (int y = 0; y < hh; ++y)
    for (int x = 0; x < hw; ++x) std::memmove(px + (y * hw + x) * 4, px + (2 * y * w + 2 * x) * 4, 4);
  pic->w = hw;
  pic->h = hh;
}

bool decode_picture(const uint8_t* file, uint32_t size, bool halve, Picture* out) {
  int w = 0, h = 0, channels;
  uint8_t* px = stbi_load_from_memory(file, static_cast<int>(size), &w, &h, &channels, 4);
  if (!px) return false;
  out->rgba = {px, stbi_image_free};
  out->w = w;
  out->h = h;
  if (!halve || w < 2 || h < 2) return true;
  // In place: a pixel is written only after its own four are read.
  const int hw = w / 2, hh = h / 2;
  for (int y = 0; y < hh; ++y)
    for (int x = 0; x < hw; ++x) {
      const uint8_t* at[4] = {px + (2 * y * w + 2 * x) * 4, px + (2 * y * w + 2 * x + 1) * 4,
                              px + ((2 * y + 1) * w + 2 * x) * 4, px + ((2 * y + 1) * w + 2 * x + 1) * 4};
      int sum[3] = {}, alpha = 0;
      for (const uint8_t* p : at) {
        alpha += p[3];
        for (int c = 0; c < 3; ++c) sum[c] += p[c] * p[3];
      }
      uint8_t* to = px + (y * hw + x) * 4;
      for (int c = 0; c < 3; ++c) to[c] = static_cast<uint8_t>(alpha ? sum[c] / alpha : 0);
      to[3] = static_cast<uint8_t>(alpha / 4);
    }
  out->w = hw;
  out->h = hh;
  return true;
}

}  // namespace pif
