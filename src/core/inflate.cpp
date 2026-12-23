#include "core/inflate.h"

#include <cstring>

namespace pif {

namespace {

struct Bits {
  const uint8_t* in;
  size_t len, pos = 0;
  uint32_t buf = 0;
  int count = 0;
  bool bad = false;

  int need(int n) {
    while (count < n) {
      if (pos >= len) {
        bad = true;
        return 0;
      }
      buf |= static_cast<uint32_t>(in[pos++]) << count;
      count += 8;
    }
    const int v = static_cast<int>(buf & ((1u << n) - 1));
    buf >>= n;
    count -= n;
    return v;
  }
};

// Canonical Huffman decoding table (as in zlib's puff.c).
struct Huffman {
  uint16_t count[16];
  uint16_t symbol[288];
};

int build(Huffman& h, const uint8_t* lengths, int n) {
  std::memset(h.count, 0, sizeof h.count);
  for (int s = 0; s < n; ++s) h.count[lengths[s]]++;
  if (h.count[0] == n) return 0;
  int left = 1;
  for (int len = 1; len < 16; ++len) {
    left <<= 1;
    left -= h.count[len];
    if (left < 0) return -1;  // over-subscribed
  }
  uint16_t offs[16];
  offs[1] = 0;
  for (int len = 1; len < 15; ++len) offs[len + 1] = static_cast<uint16_t>(offs[len] + h.count[len]);
  for (int s = 0; s < n; ++s)
    if (lengths[s]) h.symbol[offs[lengths[s]]++] = static_cast<uint16_t>(s);
  return left;
}

int decode(Bits& b, const Huffman& h) {
  int code = 0, first = 0, index = 0;
  for (int len = 1; len < 16; ++len) {
    code |= b.need(1);
    if (b.bad) return -1;
    const int count = h.count[len];
    if (code - count < first) return h.symbol[index + (code - first)];
    index += count;
    first += count;
    first <<= 1;
    code <<= 1;
  }
  return -1;
}

const uint16_t kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                               35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const uint16_t kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129,
                                193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

bool codes(Bits& b, const Huffman& lit, const Huffman& dist, uint8_t* out, size_t cap, size_t& o) {
  for (;;) {
    int sym = decode(b, lit);
    if (sym < 0) return false;
    if (sym < 256) {
      if (o >= cap) return false;
      out[o++] = static_cast<uint8_t>(sym);
    } else if (sym == 256) {
      return true;
    } else {
      sym -= 257;
      if (sym >= 29) return false;
      const int len = kLenBase[sym] + b.need(kLenExtra[sym]);
      const int ds = decode(b, dist);
      if (ds < 0 || ds >= 30) return false;
      const size_t d = kDistBase[ds] + static_cast<size_t>(b.need(kDistExtra[ds]));
      if (b.bad || d > o || o + len > cap) return false;
      for (int i = 0; i < len; ++i, ++o) out[o] = out[o - d];
    }
  }
}

bool fixed(Bits& b, uint8_t* out, size_t cap, size_t& o) {
  static Huffman lit, dist;
  static bool ready = false;
  if (!ready) {
    uint8_t l[288];
    int s = 0;
    for (; s < 144; ++s) l[s] = 8;
    for (; s < 256; ++s) l[s] = 9;
    for (; s < 280; ++s) l[s] = 7;
    for (; s < 288; ++s) l[s] = 8;
    build(lit, l, 288);
    for (s = 0; s < 30; ++s) l[s] = 5;
    build(dist, l, 30);
    ready = true;
  }
  return codes(b, lit, dist, out, cap, o);
}

bool dynamic(Bits& b, uint8_t* out, size_t cap, size_t& o) {
  static const uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
  const int nlen = b.need(5) + 257, ndist = b.need(5) + 1, ncode = b.need(4) + 4;
  if (b.bad || nlen > 286 || ndist > 30) return false;
  uint8_t lengths[320] = {};
  for (int i = 0; i < ncode; ++i) lengths[kOrder[i]] = static_cast<uint8_t>(b.need(3));
  Huffman lencode, lit, dist;
  if (build(lencode, lengths, 19) != 0) return false;
  int i = 0;
  while (i < nlen + ndist) {
    int sym = decode(b, lencode);
    if (sym < 0) return false;
    if (sym < 16) {
      lengths[i++] = static_cast<uint8_t>(sym);
      continue;
    }
    uint8_t len = 0;
    int rep;
    if (sym == 16) {
      if (i == 0) return false;
      len = lengths[i - 1];
      rep = 3 + b.need(2);
    } else if (sym == 17) {
      rep = 3 + b.need(3);
    } else {
      rep = 11 + b.need(7);
    }
    if (b.bad || i + rep > nlen + ndist) return false;
    while (rep--) lengths[i++] = len;
  }
  if (lengths[256] == 0) return false;
  const int el = build(lit, lengths, nlen);
  if (el < 0 || (el > 0 && nlen - lit.count[0] != 1)) return false;
  const int ed = build(dist, lengths + nlen, ndist);
  if (ed < 0 || (ed > 0 && ndist - dist.count[0] != 1)) return false;
  return codes(b, lit, dist, out, cap, o);
}

uint32_t adler32(const uint8_t* p, size_t n) {
  uint32_t a = 1, b = 0;
  while (n) {
    size_t chunk = n < 5552 ? n : 5552;
    n -= chunk;
    while (chunk--) {
      a += *p++;
      b += a;
    }
    a %= 65521;
    b %= 65521;
  }
  return (b << 16) | a;
}

}  // namespace

// The DEFLATE blocks (RFC 1951) from b into out; the output size or -1.
static long inflate_blocks(Bits& b, uint8_t* out, size_t out_cap) {
  size_t o = 0;
  int last;
  do {
    last = b.need(1);
    const int type = b.need(2);
    if (b.bad) return -1;
    bool ok;
    if (type == 0) {
      b.buf = 0;
      b.count = 0;  // stored: byte aligned
      if (b.pos + 4 > b.len) return -1;
      const unsigned len = b.in[b.pos] | (b.in[b.pos + 1] << 8);
      const unsigned nlen = b.in[b.pos + 2] | (b.in[b.pos + 3] << 8);
      b.pos += 4;
      if (len != (~nlen & 0xFFFF) || b.pos + len > b.len || o + len > out_cap) return -1;
      std::memcpy(out + o, b.in + b.pos, len);
      b.pos += len;
      o += len;
      ok = true;
    } else if (type == 1) {
      ok = fixed(b, out, out_cap, o);
    } else if (type == 2) {
      ok = dynamic(b, out, out_cap, o);
    } else {
      return -1;
    }
    if (!ok || b.bad) return -1;
  } while (!last);
  return static_cast<long>(o);
}

long zlib_inflate(const uint8_t* in, size_t in_len, uint8_t* out, size_t out_cap) {
  if (in_len < 6) return -1;
  const int cmf = in[0], flg = in[1];
  if ((cmf & 0x0F) != 8 || ((cmf << 8) | flg) % 31 != 0 || (flg & 0x20)) return -1;
  Bits b{in + 2, in_len - 6};
  const long o = inflate_blocks(b, out, out_cap);
  if (o < 0) return -1;
  const uint8_t* t = in + in_len - 4;
  const uint32_t want = (static_cast<uint32_t>(t[0]) << 24) | (t[1] << 16) | (t[2] << 8) | t[3];
  return adler32(out, static_cast<size_t>(o)) == want ? o : -1;
}

long raw_inflate(const uint8_t* in, size_t in_len, uint8_t* out, size_t out_cap) {
  Bits b{in, in_len};
  return inflate_blocks(b, out, out_cap);
}

}  // namespace pif
