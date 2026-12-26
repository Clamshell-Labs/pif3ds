#include "app/look_layer.h"

#include <cmath>
#include <cstring>

#include "core/swizzle.h"
#include "gfx/sprites.h"
#include "ui/painter.h"

namespace pif::app {

using world::Look;
using Action = world::LookPainter::Action;

LookLayer::~LookLayer() {
  if (ready_) C3D_TexDelete(&tex_);
  for (Wall& w : walls_)
    if (w.tex.data) C3D_TexDelete(&w.tex);
}

bool LookLayer::init(const char* path, const world::WearData* wear, Arena& arena) {
  if (ready_ || !painter_.open(path, wear, arena)) return ready_;
  if (!C3D_TexInit(&tex_, kTex, kTex, GPU_RGBA8)) {
    painter_.close();
    return false;
  }
  C3D_TexSetFilter(&tex_, GPU_NEAREST, GPU_NEAREST);
  std::memset(tex_.data, 0, tex_.size);
  C3D_TexFlush(&tex_);
  return ready_ = true;
}

const LookLayer::Slot* LookLayer::find(const Look& look, Action a) const {
  for (const Slot& s : slots_)
    if (s.used && s.action == a && s.look == look) return &s;
  return nullptr;
}

const LookLayer::Slot* LookLayer::get(const Look& look, Action a) {
  if (!ready_) return nullptr;
  Slot* s = const_cast<Slot*>(find(look, a));
  if (!s) {
    s = &slots_[0];
    for (Slot& o : slots_)
      if (!o.used || (s->used && o.last < s->last)) s = &o;
    if (s->used && s->last + 2 > clock_) return nullptr;  // the GPU may still draw it
    static uint8_t px[kCell * kCell * 4];
    s->used = true;
    s->look = look;
    s->action = a;
    s->drawable = painter_.compose(look, a, px);
    const int size = world::LookPainter::size(a), i = static_cast<int>(s - slots_);
    auto* out = static_cast<uint32_t*>(tex_.data);
    for (int y = 0; s->drawable && y < size; ++y)
      for (int x = 0; x < size; ++x) {
        const uint8_t* p = px + (y * size + x) * 4;
        out[morton_offset(static_cast<uint32_t>(i % kAcross * kCell + x), static_cast<uint32_t>(i / kAcross * kCell + y), kTex)] =
            static_cast<uint32_t>(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3];
      }
    C3D_TexFlush(&tex_);
  }
  s->last = clock_;
  return s->drawable ? s : nullptr;
}

void LookLayer::prepare(const Look& look) {
  if (!ready_) return;
  for (int a = world::LookPainter::Walk; a <= world::LookPainter::Dive; ++a) {
    if (find(look, static_cast<Action>(a))) continue;
    get(look, static_cast<Action>(a));
    return;
  }
}

bool LookLayer::draw(const Look& look, Action a, int pattern, int dir, float foot_x, float foot_y, int bush_px, uint8_t opacity,
                     int clip_top_px, float depth) {
  const Slot* s = get(look, a);
  if (!s) return false;
  const int i = static_cast<int>(s - slots_);
  const world::SheetInfo sheet = {static_cast<uint16_t>(i % kAcross * kCell), static_cast<uint16_t>(i / kAcross * kCell),
                                  world::LookPainter::kFrame, world::LookPainter::kFrame};
  gfx::draw_frame(&tex_, sheet, pattern, dir, foot_x, foot_y, bush_px, opacity, clip_top_px, depth);
  return true;
}

// The boxes here are larger than the game's, and pictures keep their size, so
// the wallpaper goes on past its frame as in a mirror.
bool LookLayer::wallpaper(int n, bool whole, float x, float y, float depth) {
  constexpr int kSize = 256, kLeft = 6, kTop = 32, kRight = 6, kBottom = 6;  // the frame around the picture
  if (!ready_) return false;
  Wall* w = nullptr;
  for (Wall& o : walls_)
    if (o.n == n && o.whole == whole) w = &o;
  if (!w) {
    w = walls_[0].last <= walls_[1].last ? &walls_[0] : &walls_[1];
    if (w->last + 2 > clock_) return false;  // the GPU may still draw it
    if (!w->tex.data) {
      if (!C3D_TexInit(&w->tex, kSize, kSize, GPU_RGBA8)) return false;
      C3D_TexSetFilter(&w->tex, GPU_NEAREST, GPU_NEAREST);
    }
    w->n = n;
    w->whole = whole;
    w->w = w->h = 0;
    Picture pic;
    if (painter_.wallpaper(n, &pic) && pic.w <= kSize && pic.h <= kSize && pic.w > kLeft + kRight && pic.h > kTop + kBottom) {
      w->w = whole ? pic.w : ui::Painter::kWallW;
      w->h = whole ? pic.h : ui::Painter::kWallH;
      const int iw = pic.w - kLeft - kRight, ih = pic.h - kTop - kBottom;
      const auto mirrored = [](int at, int size) {
        at = ((at % (2 * size)) + 2 * size) % (2 * size);
        return at < size ? at : 2 * size - 1 - at;
      };
      auto* out = static_cast<uint32_t*>(w->tex.data);
      for (int py = 0; py < w->h; ++py)
        for (int px = 0; px < w->w; ++px) {
          const int sx = whole ? px : kLeft + mirrored(px - (w->w - iw) / 2, iw);
          const int sy = whole ? py : kTop + mirrored(py - (w->h - ih) / 2, ih);
          const uint8_t* c = pic.rgba.get() + (sy * pic.w + sx) * 4;
          out[morton_offset(static_cast<uint32_t>(px), static_cast<uint32_t>(py), kSize)] =
              static_cast<uint32_t>(c[0]) << 24 | c[1] << 16 | c[2] << 8 | c[3];
        }
      C3D_TexFlush(&w->tex);
    }
  }
  w->last = clock_;
  if (!w->w) return false;
  constexpr float kT = kSize;
  const Tex3DS_SubTexture sub = {static_cast<u16>(w->w), static_cast<u16>(w->h), 0.0f, 1.0f, static_cast<float>(w->w) / kT,
                                 1.0f - static_cast<float>(w->h) / kT};
  C2D_DrawImageAt(C2D_Image{&w->tex, &sub}, std::floor(x), std::floor(y), depth, nullptr, 1.0f, 1.0f);
  return true;
}

bool LookLayer::portrait(const Look& look, float x, float y, int scale, float depth) {
  const Slot* s = get(look, Action::Portrait);
  if (!s) return false;
  constexpr int kP = world::LookPainter::kPortrait;
  const int i = static_cast<int>(s - slots_), sx = i % kAcross * kCell, sy = i / kAcross * kCell;
  constexpr float kT = kTex;
  const Tex3DS_SubTexture sub = {kP, kP, static_cast<float>(sx) / kT, 1.0f - static_cast<float>(sy) / kT,
                                 static_cast<float>(sx + kP) / kT, 1.0f - static_cast<float>(sy + kP) / kT};
  C2D_DrawImageAt(C2D_Image{&tex_, &sub}, std::floor(x), std::floor(y), depth, nullptr, static_cast<float>(scale),
                  static_cast<float>(scale));
  return true;
}

}  // namespace pif::app
