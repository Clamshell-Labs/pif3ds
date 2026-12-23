#include "app/battle_art.h"

#include <algorithm>
#include <cmath>

namespace pif::app {

namespace {
constexpr float kRadians = 3.14159265f / 180;
constexpr int kW = 400, kH = 240;
// The PC shows a background whole, 512x288. Of the same picture this screen
// has the part that puts what is behind each Pokémon behind ours.
constexpr int kBackX = 56, kBackY = 44;
constexpr int kCell = 96;

void blend(int mode) {
  C2D_Flush();
  C3D_AlphaBlend(mode == 1 ? GPU_BLEND_ADD : GPU_BLEND_REVERSE_SUBTRACT, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_ZERO, GPU_ONE);
}
void blend_normally() {  // as C2D_Prepare sets it
  C2D_Flush();
  C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA);
}
u32 colour(const float c[4], float alpha) {
  auto u = [](float v) { return static_cast<u8>(std::clamp(v, 0.0f, 255.0f)); };
  return C2D_Color32(u(c[0]), u(c[1]), u(c[2]), u(alpha * 255));
}
}  // namespace

BattleArtLayer::~BattleArtLayer() {
  for (Slot& s : slots_) free(s);
}

void BattleArtLayer::free(Slot& s) {
  if (s.id != battle::kNoFx) C3D_TexDelete(&s.tex);
  s.id = battle::kNoFx;
}

void BattleArtLayer::next_frame() {
  ++clock_;
  for (Slot& s : slots_)
    if (s.id != battle::kNoFx && s.used + 180 < clock_) free(s);
}

BattleArtLayer::Slot* BattleArtLayer::find(int id) {
  if (id == battle::kNoFx) return nullptr;
  for (Slot& s : slots_)
    if (s.id == id) {
      s.used = clock_;
      return &s;
    }
  return nullptr;
}

BattleArtLayer::Slot* BattleArtLayer::get(int id) {
  if (Slot* s = find(id)) return s;
  battle::FxPicture pic;
  if (!pack_.picture(id, &pic)) return nullptr;
  // What the GPU can't be drawing any more makes room.
  Slot* to = nullptr;
  for (Slot& s : slots_)
    if (s.id == battle::kNoFx || (s.used + 2 < clock_ && s.id != back_ && s.id != base_)) {
      free(s);
      to = &s;
    }
  if (!to || !C3D_TexInit(&to->tex, static_cast<u16>(pic.tex_w), static_cast<u16>(pic.tex_h), pic.alpha ? GPU_RGBA8 : GPU_RGB565)) return nullptr;
  C3D_TexSetFilter(&to->tex, GPU_NEAREST, GPU_NEAREST);
  if (!pack_.pixels(pic, to->tex.data)) {
    C3D_TexDelete(&to->tex);
    return nullptr;
  }
  C3D_TexFlush(&to->tex);
  to->id = id;
  to->pic = pic;
  to->used = clock_;
  return to;
}

Tex3DS_SubTexture BattleArtLayer::part(const Slot& s, int x, int y, int w, int h) {
  const float tw = static_cast<float>(s.pic.tex_w), th = static_cast<float>(s.pic.tex_h);
  return {static_cast<u16>(w), static_cast<u16>(h), static_cast<float>(x) / tw, 1.0f - static_cast<float>(y) / th,
          static_cast<float>(x + w) / tw, 1.0f - static_cast<float>(y + h) / th};
}

void BattleArtLayer::enter(int map, bool surfing, int terrain, int time) {
  leave();
  if (!pack_.is_open()) return;
  int back, base;
  pack_.backdrop(map, surfing, terrain, time, &back, &base);
  if (get(back)) back_ = back;
  if (get(base)) base_ = base;
}

bool BattleArtLayer::backdrop() {
  Slot* s = get(back_);
  if (!s) return false;
  const Tex3DS_SubTexture sub = part(*s, 0, 0, s->pic.w, s->pic.h);
  C2D_DrawImageAt(C2D_Image{&s->tex, &sub}, -kBackX, -kBackY, 0.5f, nullptr, 1.0f, 1.0f);
  if (Slot* b = get(base_)) {
    // The same ground under both: ours is as near as theirs at one pixel to a pixel.
    const Tex3DS_SubTexture ground = part(*b, 0, 0, b->pic.w, b->pic.h);
    const int middle = b->pic.h * 3 / 5;
    for (const auto& [x, feet] : {std::pair{304, 98}, std::pair{96, 178}})
      C2D_DrawImageAt(C2D_Image{&b->tex, &ground}, static_cast<float>(x - b->pic.w / 2), static_cast<float>(feet - middle), 0.505f, nullptr, 1.0f, 1.0f);
  }
  return true;
}

bool BattleArtLayer::prepare(const battle::FxAnim& a) {
  cuts_.clear();
  sheet_ = pack_.sheet(a.sheet(), &cuts_);
  if (sheet_ < 0) sheet_ = battle::kNoFx;
  if (sheet_ != battle::kNoFx && !get(sheet_)) return false;
  for (int i = 0; i < a.timings(); ++i)
    if (const battle::FxTiming t = a.timing(i); t.type == 1 || t.type == 3) get(t.picture);
  return true;
}

void BattleArtLayer::plane(const battle::FxPlane& p) {
  const float alpha = std::clamp(p.opacity / 255, 0.0f, 1.0f), over = std::clamp(p.color[3] / 255, 0.0f, 1.0f);
  if (alpha <= 0) return;
  if (p.picture == battle::kNoFx) {
    if (over > 0) C2D_DrawRectSolid(0, 0, 0.55f, kW, kH, colour(p.color, alpha * over));
    return;
  }
  Slot* s = find(p.picture);
  if (!s) return;
  const Tex3DS_SubTexture sub = part(*s, 0, 0, s->pic.w, s->pic.h);
  C2D_ImageTint tint;
  C2D_PlainImageTint(&tint, colour(p.color, alpha), over);
  const int w = s->pic.w, h = s->pic.h;
  auto from = [](float shift, int size) {
    const int v = static_cast<int>(std::floor(shift)) % size;
    return v > 0 ? v - size : v;
  };
  for (int y = from(-p.oy - kBackY, h); y < kH; y += h)
    for (int x = from(-p.ox - kBackX, w); x < kW; x += w)
      C2D_DrawImageAt(C2D_Image{&s->tex, &sub}, static_cast<float>(x), static_cast<float>(y), 0.55f, &tint, 1.0f, 1.0f);
}

void BattleArtLayer::sprite(const battle::FxSprite& s, int handle) {
  C2D_Image img{};
  Tex3DS_SubTexture sub;
  int ox = 0, oy = 0, w = kCell, h = kCell;
  float zx = s.zoom_x, zy = s.zoom_y;
  if (s.battler >= 0) {
    img = battlers_->image(handle);
    zx = zy = 1;  // a Pokémon's own pixels are never scaled
    if (s.zoom_x < 0.25f || s.zoom_y < 0.25f) return;
  } else {
    const auto cut = std::find_if(cuts_.begin(), cuts_.end(), [&](const battle::FxCut& c) { return c.pattern == s.pattern; });
    Slot* slot = cut == cuts_.end() ? nullptr : find(sheet_);
    if (!slot) return;
    sub = part(*slot, cut->x, cut->y, cut->w, cut->h);
    img = {&slot->tex, &sub};
    ox = cut->ox, oy = cut->oy, w = cut->w, h = cut->h;
  }
  if (s.mirror) ox = kCell - ox - w;
  if (zx <= 0 || zy <= 0) return;
  C2D_DrawParams d;
  d.pos = {std::floor(s.x + 0.5f), std::floor(s.y + 0.5f), static_cast<float>(w) * (s.mirror ? -zx : zx), static_cast<float>(h) * zy};
  d.center = {static_cast<float>(kCell / 2 - ox) * zx, static_cast<float>(kCell / 2 - oy) * zy};
  d.depth = 0.55f;
  d.angle = -s.angle * kRadians;
  C2D_ImageTint tint;
  C2D_PlainImageTint(&tint, C2D_Color32(static_cast<u8>(s.tint >> 24), static_cast<u8>(s.tint >> 16), static_cast<u8>(s.tint >> 8), static_cast<u8>(s.opacity)),
                     static_cast<float>(s.tint & 0xFF) / 255);
  if (s.blend) blend(s.blend);
  C2D_DrawImage(img, &d, &tint);
  // The tone: the picture's shape again, all in its colour.
  for (const auto& [rgb, mode] : {std::pair{s.light, 1}, std::pair{s.shade, 2}}) {
    if (!rgb) continue;
    C2D_PlainImageTint(&tint, C2D_Color32(static_cast<u8>(rgb >> 16), static_cast<u8>(rgb >> 8), static_cast<u8>(rgb), static_cast<u8>(s.opacity)), 1);
    blend(mode);
    C2D_DrawImage(img, &d, &tint);
  }
  if (s.blend || s.light || s.shade) blend_normally();
}

}  // namespace pif::app
