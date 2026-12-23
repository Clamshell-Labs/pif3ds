#include "convert/png.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include <zlib.h>

namespace pif::convert {

namespace {
uint32_t be32(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) | (static_cast<uint32_t>(p[2]) << 8) | p[3];
}

bool unfilter_row(uint8_t ft, const uint8_t* in, const uint8_t* prev, uint8_t* line, size_t stride, size_t bpp) {
  for (size_t i = 0; i < stride; ++i) {
    const int a = i >= bpp ? line[i - bpp] : 0;
    const int b = prev[i];
    const int c = i >= bpp ? prev[i - bpp] : 0;
    int pred;
    switch (ft) {
      case 0: pred = 0; break;
      case 1: pred = a; break;
      case 2: pred = b; break;
      case 3: pred = (a + b) >> 1; break;
      case 4: {
        const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
        pred = (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
        break;
      }
      default: return false;
    }
    line[i] = static_cast<uint8_t>(in[i] + pred);
  }
  return true;
}
}  // namespace

bool decode_png_rows(const uint8_t* data, size_t size, int* width, int* height, const PngRowFn& row_fn,
                     std::string* err_out) {
  std::string scratch;
  std::string* err = err_out ? err_out : &scratch;
  static const uint8_t kSig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
  if (size < 8 || std::memcmp(data, kSig, 8) != 0) {
    *err = "not a PNG";
    return false;
  }
  // First pass over the chunks: header, palette, transparency.
  const uint8_t* ihdr = nullptr;
  const uint8_t* pal = nullptr;
  size_t pal_len = 0;
  const uint8_t* trns = nullptr;
  size_t trns_len = 0;
  for (size_t pos = 8; pos + 12 <= size;) {
    const uint32_t len = be32(data + pos);
    const uint8_t* type = data + pos + 4;
    const uint8_t* body = data + pos + 8;
    if (pos + 12 + static_cast<size_t>(len) > size) break;
    pos += 12 + static_cast<size_t>(len);
    if (!std::memcmp(type, "IHDR", 4) && len >= 13) ihdr = body;
    else if (!std::memcmp(type, "PLTE", 4)) pal = body, pal_len = len;
    else if (!std::memcmp(type, "tRNS", 4)) trns = body, trns_len = len;
    else if (!std::memcmp(type, "IEND", 4)) break;
  }
  if (!ihdr) {
    *err = "no IHDR";
    return false;
  }
  const int w = static_cast<int>(be32(ihdr)), h = static_cast<int>(be32(ihdr + 4));
  const int depth = ihdr[8], ctype = ihdr[9], interlace = ihdr[12];
  if (interlace != 0) {
    *err = "interlaced PNG not supported";
    return false;
  }
  int channels;
  switch (ctype) {
    case 0: channels = 1; break;
    case 2: channels = 3; break;
    case 3: channels = 1; break;
    case 4: channels = 2; break;
    case 6: channels = 4; break;
    default: *err = "colour type " + std::to_string(ctype); return false;
  }
  // The depths PNG allows for each colour type; others would read past the palette.
  const bool depth_ok = depth == 8 || (depth == 16 && ctype != 3) ||
                        ((depth == 1 || depth == 2 || depth == 4) && (ctype == 0 || ctype == 3));
  if (!depth_ok) {
    *err = "bit depth " + std::to_string(depth);
    return false;
  }
  if (w <= 0 || h <= 0 || w > 65535 || h > 65535 || static_cast<uint64_t>(w) * static_cast<uint64_t>(h) > (64u << 20)) {
    *err = "bad size";
    return false;
  }
  *width = w;
  *height = h;
  const size_t bpp_bits = static_cast<size_t>(channels) * static_cast<size_t>(depth);
  const size_t stride = (static_cast<size_t>(w) * bpp_bits + 7) / 8;
  const size_t bpp = bpp_bits >= 8 ? (bpp_bits + 7) / 8 : 1;
  uint8_t lut[256][4];
  if (ctype == 3) {
    for (int i = 0; i < 256; ++i) {
      for (int c = 0; c < 3; ++c) lut[i][c] = static_cast<size_t>(i * 3 + c) < pal_len ? pal[i * 3 + c] : 0;
      lut[i][3] = static_cast<size_t>(i) < trns_len ? trns[i] : 255;
    }
  }
  // Two unfiltered rows, one filtered input row, one RGBA row.
  std::vector<uint8_t> in(stride + 1), rows(stride * 2, 0), rgba(static_cast<size_t>(w) * 4);
  std::vector<int> s(static_cast<size_t>(w) * channels);
  z_stream z{};
  if (inflateInit(&z) != Z_OK) {
    *err = "zlib";
    return false;
  }
  size_t pos = 8;
  int r = 0;
  size_t have = 0;
  bool ok = true, ended = false;
  auto next_idat = [&]() {
    while (pos + 12 <= size) {
      const uint32_t len = be32(data + pos);
      const uint8_t* type = data + pos + 4;
      if (pos + 12 + static_cast<size_t>(len) > size) return false;
      const uint8_t* body = data + pos + 8;
      pos += 12 + static_cast<size_t>(len);
      if (!std::memcmp(type, "IDAT", 4)) {
        z.next_in = const_cast<uint8_t*>(body);
        z.avail_in = len;
        return true;
      }
      if (!std::memcmp(type, "IEND", 4)) return false;
    }
    return false;
  };
  while (ok && r < h) {
    z.next_out = in.data() + have;
    z.avail_out = static_cast<uInt>(in.size() - have);
    if (z.avail_in == 0 && !ended && !next_idat()) {
      ok = false;
      break;
    }
    const int ret = inflate(&z, Z_NO_FLUSH);
    if (ret == Z_STREAM_END) ended = true;
    else if (ret != Z_OK && ret != Z_BUF_ERROR) ok = false;
    have = in.size() - z.avail_out;
    if (have < in.size()) {
      if (ended) ok = false;
      continue;
    }
    have = 0;
    uint8_t* line = rows.data() + (r & 1) * stride;
    const uint8_t* prev = r ? rows.data() + ((r - 1) & 1) * stride : nullptr;
    std::vector<uint8_t> zero;
    if (!prev) {
      zero.assign(stride, 0);
      prev = zero.data();
    }
    if (!unfilter_row(in[0], in.data() + 1, prev, line, stride, bpp)) {
      inflateEnd(&z);
      *err = "bad filter";
      return false;
    }
    uint8_t* o = rgba.data();
    if (ctype == 6 && depth == 8) {
      std::memcpy(o, line, rgba.size());
    } else if (ctype == 3) {
      const int per = depth >= 8 ? 1 : 8 / depth, mask = (1 << depth) - 1;
      for (int x = 0; x < w; ++x, o += 4) {
        const int v = depth == 8 ? line[x] : (line[x / per] >> (8 - depth * (x % per + 1))) & mask;
        std::memcpy(o, lut[v], 4);
      }
    } else {
      // Grey, grey+alpha, RGB, 16-bit: samples to 8 bits as png.rb does
      // (16-bit keeps the high byte; low depths scale by 255 / max).
      const int n = w * channels;
      for (int i = 0; i < n; ++i) {
        if (depth == 16) s[static_cast<size_t>(i)] = line[i * 2];
        else if (depth == 8) s[static_cast<size_t>(i)] = line[i];
        else {
          const int mask = (1 << depth) - 1, per = 8 / depth;
          s[static_cast<size_t>(i)] = ((line[i / per] >> (8 - depth * (i % per + 1))) & mask) * (255 / mask);
        }
      }
      for (int x = 0; x < w; ++x, o += 4) {
        const size_t X = static_cast<size_t>(x);
        switch (ctype) {
          case 0: o[0] = o[1] = o[2] = static_cast<uint8_t>(s[X]); o[3] = 255; break;
          case 4: o[0] = o[1] = o[2] = static_cast<uint8_t>(s[X * 2]); o[3] = static_cast<uint8_t>(s[X * 2 + 1]); break;
          case 2:
            for (int c = 0; c < 3; ++c) o[c] = static_cast<uint8_t>(s[X * 3 + static_cast<size_t>(c)]);
            o[3] = 255;
            break;
          default:
            for (int c = 0; c < 4; ++c) o[c] = static_cast<uint8_t>(s[X * 4 + static_cast<size_t>(c)]);
            break;
        }
      }
    }
    if (!row_fn(r, rgba.data())) break;  // the caller has what it needs
    ++r;
  }
  inflateEnd(&z);
  if (!ok) *err = "bad image data";
  return ok;
}

bool decode_png(const uint8_t* data, size_t size, Image* out, std::string* err) {
  *out = Image{};
  int w = 0, h = 0;
  Image img;
  const bool ok = decode_png_rows(data, size, &w, &h, [&](int y, const uint8_t* row) {
    if (img.empty()) img = Image(w, h);
    std::memcpy(img.rgba.data() + static_cast<size_t>(y) * w * 4, row, static_cast<size_t>(w) * 4);
    return true;
  }, err);
  if (!ok) return false;
  *out = std::move(img);
  return true;
}

Image Image::crop(int x, int y, int cw, int ch) const {
  // Rows are read from the flat buffer like the Ruby exporter's byteslice
  // (a crop past the right edge wraps into the next row); bytes past the end stay clear.
  Image out(std::max(cw, 0), std::max(ch, 0));
  if (out.empty()) return out;
  for (int r = 0; r < ch; ++r) {
    const int64_t off = ((static_cast<int64_t>(y) + r) * w + x) * 4;
    if (off < 0 || static_cast<size_t>(off) >= rgba.size()) continue;
    const size_t n = std::min(static_cast<size_t>(cw) * 4, rgba.size() - static_cast<size_t>(off));
    std::memcpy(&out.rgba[static_cast<size_t>(r) * cw * 4], &rgba[static_cast<size_t>(off)], n);
  }
  return out;
}

Image Image::half(bool* exact) const {
  Image out(w / 2, h / 2);
  *exact = true;
  const size_t stride = static_cast<size_t>(w) * 4;
  for (int r = 0; r < out.h; ++r) {
    const uint8_t* row0 = &rgba[static_cast<size_t>(r) * 2 * stride];
    const uint8_t* row1 = row0 + stride;
    for (int c = 0; c < out.w; ++c) {
      const uint8_t* a = row0 + c * 8;
      std::memcpy(&out.rgba[(static_cast<size_t>(r) * out.w + c) * 4], a, 4);
      if (*exact && (std::memcmp(a + 4, a, 4) || std::memcmp(row1 + c * 8, a, 4) || std::memcmp(row1 + c * 8 + 4, a, 4)))
        *exact = false;
    }
  }
  return out;
}

void Image::blit(const Image& src, int x, int y) {
  if (src.empty() || x < 0 || y < 0 || x > w - src.w || y > h - src.h) return;  // only whole images land
  for (int r = 0; r < src.h; ++r)
    std::memcpy(&rgba[(static_cast<size_t>(y + r) * w + x) * 4], &src.rgba[static_cast<size_t>(r) * src.w * 4],
                static_cast<size_t>(src.w) * 4);
}

void Image::over(const Image& src, int x, int y) {
  for (int r = 0; r < src.h; ++r) {
    const int dy = y + r;
    if (dy < 0 || dy >= h) continue;
    for (int c = 0; c < src.w; ++c) {
      const int dx = x + c;
      if (dx < 0 || dx >= w) continue;
      const uint8_t* s = &src.rgba[(static_cast<size_t>(r) * src.w + c) * 4];
      uint8_t* d = &rgba[(static_cast<size_t>(dy) * w + dx) * 4];
      const int sa = s[3];
      if (sa == 0) continue;
      if (sa == 255) {
        d[0] = s[0], d[1] = s[1], d[2] = s[2], d[3] = 255;
        continue;
      }
      const int da = d[3];
      const int oa = sa + (da * (255 - sa) + 127) / 255;
      for (int k = 0; k < 3; ++k)
        d[k] = static_cast<uint8_t>(oa == 0 ? 0 : ((s[k] * sa) + (d[k] * da * (255 - sa) + 127) / 255 + oa / 2) / oa);
      d[3] = static_cast<uint8_t>(oa);
    }
  }
}

}  // namespace pif::convert
