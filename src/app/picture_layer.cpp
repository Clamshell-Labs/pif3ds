#include "app/picture_layer.h"

#include <algorithm>
#include <cstring>

#include "core/image_decode.h"
#include "core/swizzle.h"
#include "core/symbol.h"

namespace pif::app {

namespace {
constexpr float kW = 400, kH = 240;      // the top screen
constexpr float kGameW = 512, kGameH = 384;  // the game's, whose middle half as large is 256x192 of ours

// How a picture made for the whole of the game's screen covers the wider one.
enum class Fit : uint8_t {
  None,     // half size, where the game has it
  Extend,   // and its edges go on to the screen's
  Fill,     // larger, cut off above and below
  Stretch,  // to the screen's shape
};

Fit fit_of(uint32_t name) {
  switch (name) {
    case symbol_hash("darkness"): case symbol_hash("darkness_half"): case symbol_hash("darkness_half2"):
    case symbol_hash("telescope1png"):
      return Fit::Extend;
    case symbol_hash("arceus_1"): case symbol_hash("arceus_2"): case symbol_hash("arceus_3"):
    case symbol_hash("arceus_4"): case symbol_hash("arceus_5"): case symbol_hash("arceus_6"):
    case symbol_hash("arceus_7"): case symbol_hash("arceus_8"): case symbol_hash("arceus_9"):
      return Fit::Fill;
    case symbol_hash("nightmare1"): case symbol_hash("nightmare2"): case symbol_hash("nightmare3"):
    case symbol_hash("nightmare4"): case symbol_hash("nightmare_karma3"): case symbol_hash("nightmare_karma4"):
    case symbol_hash("nightmare_karma5"): case symbol_hash("nightmare_karma6"): case symbol_hash("nightmare_karma7"):
    case symbol_hash("nightmare_karma8"):
      return Fit::Stretch;
    default: return Fit::None;
  }
}

uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24; }
}  // namespace

const uint8_t* find_picture(const PackRecord& pict, uint32_t name, uint32_t* size) {
  if (!pict || pict.size < 4) return nullptr;
  const uint32_t n = pict.data[0] | pict.data[1] << 8;
  if (4 + 12 * n > pict.size) return nullptr;
  for (uint32_t i = 0; i < n; ++i) {
    const uint8_t* r = pict.data + 4 + 12 * i;
    if (rd32(r) != name || rd32(r + 4) > pict.size || rd32(r + 8) > pict.size - rd32(r + 4)) continue;
    *size = rd32(r + 8);
    return pict.data + rd32(r + 4);
  }
  return nullptr;
}

void PictureLayer::init(const PackRecord& pict) {
  unload();
  rec_ = pict;
}

void PictureLayer::unload() {
  for (Entry& e : cache_) {
    if (e.ok) C3D_TexDelete(&e.tex);
    e = Entry{};
  }
  any_ = false;
}

bool PictureLayer::load(Entry& e, uint32_t name, float zoom) {
  uint32_t size = 0;
  const uint8_t* file = find_picture(rec_, name, &size);
  int w, h;
  if (!file || !picture_size(file, size, &w, &h)) return false;
  // Pictures go up at half size, unless the event enlarges them.
  // (The Dive Ball's sheet is the only one drawn at our size already.)
  const bool small = name == symbol_hash("DIVEBALL/thrown") && h <= 32;
  const bool halve = w > 512 || h > 512 || (zoom < 150 && !small);
  Picture pic;
  // The town map's blocks of 2x2 start one pixel in: averages would blur it.
  const bool blocks = name == symbol_hash("map/map") || name == symbol_hash("map/map_postgame");
  if (!decode_picture(file, size, halve && !blocks, &pic)) return false;
  if (blocks) keep_every_other(&pic);
  if (pic.w > 512 || pic.h > 512) return false;
  uint32_t tw = texture_dim(static_cast<uint32_t>(pic.w)), th = texture_dim(static_cast<uint32_t>(pic.h));
  const bool extend = fit_of(name) == Fit::Extend && pic.w <= 512 && pic.h <= 256;
  if (extend) tw = 512, th = 256;
  if (!C3D_TexInit(&e.tex, static_cast<u16>(tw), static_cast<u16>(th), GPU_RGBA8)) return false;
  C3D_TexSetFilter(&e.tex, GPU_LINEAR, GPU_LINEAR);
  C3D_TexSetWrap(&e.tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
  auto* out = static_cast<uint32_t*>(e.tex.data);
  const int px = extend ? (512 - pic.w) / 2 : 0, py = extend ? (256 - pic.h) / 2 : 0;
  int sw = pic.w, sh = pic.h;
  if (extend) {
    sw = 512, sh = 256;
    for (int y = 0; y < 256; ++y)
      for (int x = 0; x < 512; ++x) {
        const int sx = std::clamp(x - px, 0, pic.w - 1), sy = std::clamp(y - py, 0, pic.h - 1);
        const uint8_t* s = pic.rgba.get() + (sy * pic.w + sx) * 4;
        out[morton_offset(static_cast<uint32_t>(x), static_cast<uint32_t>(y), tw)] =
            static_cast<uint32_t>(s[0]) << 24 | s[1] << 16 | s[2] << 8 | s[3];
      }
  } else {
    swizzle_rgba8(out, tw, th, pic.rgba.get(), static_cast<uint32_t>(pic.w), static_cast<uint32_t>(pic.h));
  }
  C3D_TexFlush(&e.tex);
  e.w = static_cast<float>(w);
  e.h = static_cast<float>(h);
  e.pad_x = static_cast<float>(px);
  e.pad_y = static_cast<float>(py);
  e.texel = halve ? 2.0f : 1.0f;
  e.sub = {static_cast<u16>(sw), static_cast<u16>(sh), 0.0f, 1.0f, static_cast<float>(sw) / static_cast<float>(tw),
           1.0f - static_cast<float>(sh) / static_cast<float>(th)};
  return true;
}

const PictureLayer::Entry* PictureLayer::get(uint32_t name, float zoom) {
  Entry* oldest = &cache_[0];
  for (Entry& e : cache_) {
    if (e.name == name) {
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
  oldest->ok = load(*oldest, name, zoom);
  oldest->name = name;
  oldest->used = clock_;
  any_ = true;
  return oldest->ok ? oldest : nullptr;
}

void PictureLayer::next_frame() {
  clock_ += 1;
  // A second later: events take one picture down to put up the next.
  if (any_ && ++idle_ > 60) unload();
}

bool PictureLayer::draw_part(uint32_t name, float x, float y, int sx, int sy, int sw, int sh, float depth) {
  const Entry* e = name ? get(name, 100) : nullptr;
  if (!e) return false;
  idle_ = 0;
  Tex3DS_SubTexture sub = e->sub;
  if (sw > 0) {
    const float w = e->tex.width, h = e->tex.height;
    sub = {static_cast<u16>(sw), static_cast<u16>(sh), static_cast<float>(sx) / w, 1.0f - static_cast<float>(sy) / h,
           static_cast<float>(sx + sw) / w, 1.0f - static_cast<float>(sy + sh) / h};
  }
  C2D_DrawImageAt(C2D_Image{const_cast<C3D_Tex*>(&e->tex), &sub}, x, y, depth, nullptr, 1.0f, 1.0f);
  return true;
}

void PictureLayer::draw(const world::Pictures& pictures) {
  if (!pictures.at(0).number) return;
  idle_ = 0;
  for (int i = 0; i < world::Pictures::kMax; ++i) {
    const world::EventPicture& p = pictures.at(i);
    if (!p.number) return;
    const Entry* e = p.name ? get(p.name, std::max(p.zoom_x, p.to_zoom_x)) : nullptr;
    if (!e || p.opacity < 1) continue;
    float sx = 0.5f, sy = 0.5f;
    switch (fit_of(p.name)) {
      case Fit::Fill: sx = sy = kW / kGameW; break;
      case Fit::Stretch: sx = kW / kGameW, sy = kH / kGameH; break;
      default: break;
    }
    // The middle of the screens is the same.
    const float x = kW / 2 + (p.x - kGameW / 2) * sx, y = kH / 2 + (p.y - kGameH / 2) * sy;
    const float zx = p.zoom_x / 100 * sx * e->texel, zy = p.zoom_y / 100 * sy * e->texel;
    C2D_DrawParams d;
    d.pos = {x, y, e->sub.width * zx, e->sub.height * zy};
    d.center = {e->pad_x * zx, e->pad_y * zy};
    if (p.centred) d.center = {d.pos.w / 2, d.pos.h / 2};
    d.depth = 0.5f;
    d.angle = -p.angle * 3.14159265f / 180;
    C2D_ImageTint tint;
    C2D_AlphaImageTint(&tint, p.opacity / 255);
    C2D_DrawImage(C2D_Image{const_cast<C3D_Tex*>(&e->tex), &e->sub}, &d, &tint);
  }
}

}  // namespace pif::app
