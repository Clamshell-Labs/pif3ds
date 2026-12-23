#include "app/look_layer.h"

#include <cmath>
#include <cstring>

#include "core/swizzle.h"
#include "gfx/sprites.h"

namespace pif::app {

using world::Look;
using Action = world::LookPainter::Action;

LookLayer::~LookLayer() {
  if (ready_) C3D_TexDelete(&tex_);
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
