#include "world/charset.h"

#include "core/bytes.h"

namespace pif::world {

bool CharAtlas::load(const PackView& pack) {
  *this = CharAtlas{};
  const PackRecord h = pack.find(fourcc("CHDR"));
  const PackRecord t = pack.find(fourcc("CHTX"));
  if (!h && !t) return true;
  if (!h || !t || h.size < 8) return false;
  const uint16_t w = rd16(h.data), ht = rd16(h.data + 2), n = rd16(h.data + 4);
  if (h.size != 8u + n * 8u) return false;
  if (t.size != static_cast<uint32_t>(w) * ht * 4) return false;
  for (int i = 0; i < n; ++i) {
    const uint8_t* p = h.data + 8 + i * 8;
    const uint32_t x = rd16(p), y = rd16(p + 2), fw = rd16(p + 4), fh = rd16(p + 6);
    if (fw == 0 || fh == 0 || x + fw * 4 > w || y + fh * 4 > ht) return false;
  }
  hdr_ = h.data + 8;
  tex_ = t.data;
  w_ = w;
  h_ = ht;
  count_ = n;
  return true;
}

SheetInfo CharAtlas::sheet(int i) const {
  const uint8_t* p = hdr_ + i * 8;
  return SheetInfo{rd16(p), rd16(p + 2), rd16(p + 4), rd16(p + 6)};
}

}  // namespace pif::world
