#include "app/anim_layer.h"

#include <algorithm>
#include <cstring>

#include "app/picture_layer.h"
#include "core/image_decode.h"
#include "core/swizzle.h"

namespace pif::app {

namespace {
constexpr int kCell = 96;    // the game's are 192 pixels, five to a row
constexpr int kColumns = 5;
constexpr float kRadians = 3.14159265f / 180;
}  // namespace

AnimLayer::~AnimLayer() {
  for (Entry& e : cache_)
    if (e.ok) C3D_TexDelete(&e.tex);
}

void AnimLayer::init(const PackRecord& pict, const world::AnimData* data) {
  rec_ = pict;
  for (int id : {world::kAnimGrass, world::kAnimExclaim}) {
    world::MapAnimInfo info;
    if (data->get(id, &info)) get(id, info);
  }
}

bool AnimLayer::load(Entry& e, const world::MapAnimInfo& info) {
  for (int f = 0; f < info.frames; ++f)
    for (int i = 0; i < info.cell_count(f); ++i) {
      const uint8_t p = info.cell(f, i).pattern;
      if (e.count < kPictures && std::find(e.pattern, e.pattern + e.count, p) == e.pattern + e.count) e.pattern[e.count++] = p;
    }
  uint32_t size = 0;
  const uint8_t* file = find_picture(rec_, info.sheet, &size);
  Picture pic;
  if (!e.count || !file || !decode_picture(file, size, true, &pic)) return false;
  if (info.hue % 360) turn_hue(&pic, info.hue);
  const uint32_t tw = texture_dim(static_cast<uint32_t>(std::min(e.count, kColumns) * kCell));
  const uint32_t th = texture_dim(static_cast<uint32_t>((e.count + kColumns - 1) / kColumns * kCell));
  if (!C3D_TexInit(&e.tex, static_cast<u16>(tw), static_cast<u16>(th), GPU_RGBA8)) return false;
  C3D_TexSetFilter(&e.tex, GPU_NEAREST, GPU_NEAREST);
  auto* out = static_cast<uint32_t*>(e.tex.data);
  std::memset(out, 0, tw * th * 4);
  for (int i = 0; i < e.count; ++i) {
    const int from_x = e.pattern[i] % kColumns * kCell, from_y = e.pattern[i] / kColumns * kCell;
    const int to_x = i % kColumns * kCell, to_y = i / kColumns * kCell;
    for (int y = 0; y < kCell && from_y + y < pic.h; ++y)
      for (int x = 0; x < kCell && from_x + x < pic.w; ++x) {
        const uint8_t* s = pic.rgba.get() + ((from_y + y) * pic.w + from_x + x) * 4;
        out[morton_offset(static_cast<uint32_t>(to_x + x), static_cast<uint32_t>(to_y + y), tw)] =
            static_cast<uint32_t>(s[0]) << 24 | s[1] << 16 | s[2] << 8 | s[3];
      }
    const float w = static_cast<float>(tw), h = static_cast<float>(th);
    e.sub[i] = {kCell, kCell, static_cast<float>(to_x) / w, 1.0f - static_cast<float>(to_y) / h,
                static_cast<float>(to_x + kCell) / w, 1.0f - static_cast<float>(to_y + kCell) / h};
  }
  C3D_TexFlush(&e.tex);
  return true;
}

const AnimLayer::Entry* AnimLayer::get(int id, const world::MapAnimInfo& info) {
  Entry* oldest = &cache_[0];
  for (Entry& e : cache_) {
    if (e.id == id) {
      e.used = clock_;
      return e.ok ? &e : nullptr;
    }
    if (e.used < oldest->used) oldest = &e;
  }
  if (oldest->ok) {
    if (oldest->used + 2 > clock_) return nullptr;  // the GPU may still draw it
    C3D_TexDelete(&oldest->tex);
  }
  *oldest = Entry{};
  oldest->ok = load(*oldest, info);
  oldest->id = id;
  oldest->used = clock_;
  return oldest->ok ? oldest : nullptr;
}

void AnimLayer::draw(int id, const world::MapAnimInfo& info, int frame, int x, int y) {
  const Entry* e = get(id, info);
  if (!e) return;
  for (int i = 0; i < info.cell_count(frame); ++i) {
    const world::AnimCell c = info.cell(frame, i);
    const int at = static_cast<int>(std::find(e->pattern, e->pattern + e->count, c.pattern) - e->pattern);
    if (at >= e->count || !c.opacity) continue;
    if (c.blend) {
      C2D_Flush();
      C3D_AlphaBlend(c.blend == 1 ? GPU_BLEND_ADD : GPU_BLEND_REVERSE_SUBTRACT, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE,
                     GPU_ZERO, GPU_ONE);
    }
    const float side = static_cast<float>(kCell * c.zoom) / 100;
    C2D_DrawParams d;
    d.pos = {static_cast<float>(x + c.x / 2), static_cast<float>(y + c.y / 2), c.mirror ? -side : side, side};
    d.center = {side / 2, side / 2};
    d.depth = 0.5f;
    d.angle = -static_cast<float>(c.angle) * kRadians;
    C2D_ImageTint tint;
    C2D_AlphaImageTint(&tint, static_cast<float>(c.opacity) / 255);
    C2D_DrawImage(C2D_Image{const_cast<C3D_Tex*>(&e->tex), &e->sub[at]}, &d, &tint);
    if (c.blend) {
      C2D_Flush();
      // As C2D_Prepare sets it.
      C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA);
    }
  }
}

}  // namespace pif::app
