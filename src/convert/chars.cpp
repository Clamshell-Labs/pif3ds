#include "convert/chars.h"

#include <algorithm>
#include <numeric>

namespace pif::convert {

int CharacterAtlas::add(const Image& img, const std::string& name) {
  const int fw = img.w / 4, fh = img.h / 4;
  if (fw < 2 || fh < 2) return -1;
  const int hw = fw / 2, hh = fh / 2;
  Image out(hw * 4, hh * 4);
  bool exact = true;
  for (int row = 0; row < 4; ++row)
    for (int col = 0; col < 4; ++col) {
      bool ok = true;
      out.blit(img.crop(col * fw, row * fh, fw, fh).half(&ok), col * hw, row * hh);
      exact = exact && ok;
    }
  if (!exact) lossy_.push_back(name);
  // Frames are drawn from the middle of their feet, so the clear border that
  // all 16 share can go: the same amount left and right, and the top (but a
  // frame taller than a tile stays taller: the draw order looks at that).
  int side = (hw - 2) / 2, top = hh - 2;
  for (int y = 0; y < out.h; ++y)
    for (int x = 0; x < out.w; ++x) {
      if (out.rgba[(static_cast<size_t>(y) * out.w + x) * 4 + 3] == 0) continue;
      const int fx = x % hw;
      side = std::min({side, fx, hw - 1 - fx});
      top = std::min(top, y % hh);
    }
  side = std::max(side, 0);
  top = std::max(std::min(top, hh > 16 ? hh - 17 : top), 0);
  const int tw = hw - 2 * side, th = hh - top;
  Image cut(tw * 4, th * 4);
  for (int row = 0; row < 4; ++row)
    for (int col = 0; col < 4; ++col)
      cut.blit(out.crop(col * hw + side, row * hh + top, tw, th), col * tw, row * th);
  sheets_.push_back({std::move(cut), tw, th});
  return static_cast<int>(sheets_.size()) - 1;
}

namespace {
int pow2(int v) {
  int p = 8;
  while (p < v) p <<= 1;
  return p;
}
}  // namespace

// Skyline packing (bottom-left) into max_w columns; false if it gets taller than kMaxH.
bool CharacterAtlas::place(const std::vector<size_t>& order, int max_w, std::vector<std::pair<int, int>>* pos, int* used_w,
                           int* used_h) const {
  struct Seg {
    int x, y, w;
  };
  std::vector<Seg> sky = {{0, 0, max_w}};
  pos->assign(sheets_.size(), {0, 0});
  *used_w = *used_h = 0;
  for (size_t i : order) {
    const int w = sheets_[i].image.w, h = sheets_[i].image.h;
    int bx = -1, by = 0;
    for (size_t k = 0; k < sky.size() && sky[k].x + w <= max_w; ++k) {
      int y = 0, left = w;
      for (size_t j = k; left > 0; ++j) {
        y = std::max(y, sky[j].y);
        left -= sky[j].w;
      }
      if (bx < 0 || y < by) bx = sky[k].x, by = y;
    }
    if (bx < 0 || by + h > kMaxH) return false;
    (*pos)[i] = {bx, by};
    *used_w = std::max(*used_w, bx + w);
    *used_h = std::max(*used_h, by + h);
    std::vector<Seg> next;
    for (const Seg& s : sky) {
      const int end = s.x + s.w;
      if (s.x < bx) next.push_back({s.x, s.y, std::min(end, bx) - s.x});
      if (end > bx + w) next.push_back({std::max(s.x, bx + w), s.y, end - std::max(s.x, bx + w)});
    }
    next.push_back({bx, by + h, w});
    std::sort(next.begin(), next.end(), [](const Seg& a, const Seg& b) { return a.x < b.x; });
    sky = std::move(next);
  }
  return true;
}

bool CharacterAtlas::build(std::vector<uint8_t>* chdr, std::vector<uint8_t>* chtx, std::string* error) {
  std::vector<size_t> order(sheets_.size());
  std::iota(order.begin(), order.end(), 0);
  std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
    if (sheets_[a].image.h != sheets_[b].image.h) return sheets_[a].image.h > sheets_[b].image.h;
    return a < b;
  });
  // The width whose power-of-two texture is smallest, then the fewest pixels.
  std::vector<std::pair<int, int>> pos, best_pos;
  int aw = 0, ah = 0;
  long best_tex = 0, best_px = 0;
  for (int max_w = 64; max_w <= kMaxW; max_w *= 2) {
    int w, h;
    if (!place(order, max_w, &pos, &w, &h)) continue;
    const long tex = static_cast<long>(pow2(w)) * pow2(h), px = static_cast<long>(w) * h;
    if (aw && (tex > best_tex || (tex == best_tex && px >= best_px))) continue;
    best_tex = tex, best_px = px, aw = w, ah = h;
    best_pos = pos;
  }
  if (!aw) {
    *error = "character atlas exceeds 1024x1024";
    return false;
  }
  Image atlas(aw, ah);
  for (size_t i = 0; i < sheets_.size(); ++i) {
    Sheet& s = sheets_[i];
    s.x = best_pos[i].first;
    s.y = best_pos[i].second;
    atlas.blit(s.image, s.x, s.y);
  }
  auto put16 = [&](int v) {
    chdr->push_back(static_cast<uint8_t>(v));
    chdr->push_back(static_cast<uint8_t>(v >> 8));
  };
  chdr->clear();
  put16(aw), put16(ah), put16(static_cast<int>(sheets_.size())), put16(0);
  for (const Sheet& s : sheets_) put16(s.x), put16(s.y), put16(s.frame_w), put16(s.frame_h);
  *chtx = std::move(atlas.rgba);
  return true;
}

}  // namespace pif::convert
