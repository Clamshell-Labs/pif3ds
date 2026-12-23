#pragma once
// PNG decoding to RGBA8, the C++ twin of tools/exporter/lib/pif/png.rb (same
// colour handling, so converted packs match the Ruby exporter byte for byte).
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace pif::convert {

struct Image {
  int w = 0, h = 0;
  std::vector<uint8_t> rgba;  // w * h * 4, row-major
  bool empty() const { return w == 0 || h == 0; }

  Image() = default;
  Image(int width, int height) : w(width), h(height), rgba(static_cast<size_t>(width) * height * 4, 0) {}
  Image crop(int x, int y, int cw, int ch) const;
  // Top-left pixel of each 2x2 block; *exact = every block was uniform.
  Image half(bool* exact) const;
  void blit(const Image& src, int x, int y);   // plain copy
  void over(const Image& src, int x, int y);   // source-over like RGSS Bitmap#blt, clipped
};

// Row by row: fn(y, rgba) for y = 0.. with w * 4 bytes; return false from fn
// to stop early. Only a few rows are in memory at once (a 256 x 43,808
// tileset would otherwise need 90 MB on the 3DS).
using PngRowFn = std::function<bool(int y, const uint8_t* rgba)>;
bool decode_png_rows(const uint8_t* data, size_t size, int* w, int* h, const PngRowFn& fn, std::string* err);

// False (with *err set) on anything that isn't a non-interlaced PNG.
bool decode_png(const uint8_t* data, size_t size, Image* out, std::string* err);

}  // namespace pif::convert
