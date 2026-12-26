#include "app/painter_c2d.h"

#include <cmath>
#include <cstdlib>

#include <cstring>

#include "core/bytes.h"
#include "core/pack.h"
#include "core/swizzle.h"
#include "ui/pixel.h"
#include "ui/theme.h"

namespace pif::app {

namespace {
uint32_t hash(const char* s) {
  uint32_t h = 0x811c9dc5u;
  while (*s) h = (h ^ static_cast<uint8_t>(*s++)) * 0x01000193u;
  return h ? h : 1;
}
}  // namespace

void C2dPainter::init(BattlerCache* battlers) {
  battlers_ = battlers;
  buf_ = C2D_TextBufNew(4096);
  measure_ = C2D_TextBufNew(256);
  used_ = 0;
}

void C2dPainter::shutdown() {
  for (Slot& sl : slots_)
    if (sl.live) C3D_TexDelete(&sl.tex), sl.live = false;
  for (PixFont& f : fonts_) {
    if (f.ok) C3D_TexDelete(&f.tex);
    delete[] f.glyphs;
    f = PixFont{};
  }
  if (has_logo_) C3D_TexDelete(&logo_tex_);
  has_logo_ = false;
  unload_art();
  if (buf_) C2D_TextBufDelete(buf_);
  if (measure_) C2D_TextBufDelete(measure_);
  buf_ = measure_ = nullptr;
}

void C2dPainter::clear_text() {
  if (buf_) C2D_TextBufClear(buf_);
  used_ = 0;
}

const C2D_Text* C2dPainter::get(const char* s) {
  const uint32_t k = hash(s);
  for (int i = 0; i < used_; ++i)
    if (keys_[i] == k) return &texts_[i];
  if (used_ >= kTextSlots) clear_text();
  C2D_Text* t = &texts_[used_];
  if (!C2D_TextParse(t, buf_, s)) {  // buffer full: start over
    clear_text();
    t = &texts_[0];
    C2D_TextParse(t, buf_, s);
  }
  C2D_TextOptimize(t);
  keys_[used_++] = k;
  return t;
}

void C2dPainter::rect(float x, float y, float w, float h, uint32_t rgba, float depth) {
  C2D_DrawRectSolid(x, y, depth, w, h, col(rgba));
}

void C2dPainter::text(float x, float y, const char* s, float scale, uint32_t rgba, ui::Align a, float depth) {
  if (!s || !*s) return;
  if (const PixFont* f = pixel_font(scale)) return pix_text(*f, x, y, s, rgba, a, depth);
  if (!buf_) return;
  u32 flags = C2D_WithColor;
  if (a == ui::Align::Center) flags |= C2D_AlignCenter;
  if (a == ui::Align::Right) flags |= C2D_AlignRight;
  C2D_DrawText(get(s), flags, x, y, depth, scale, scale, col(rgba));
}

float C2dPainter::text_width(const char* s, float scale) {
  if (!s || !*s) return 0;
  if (const PixFont* f = pixel_font(scale)) return pix_width(*f, s);
  if (!buf_) return 0;
  // Measured through a scratch buffer so probing prefixes (word wrap) does
  // not evict the strings being drawn.
  C2D_TextBufClear(measure_);
  C2D_Text t;
  if (!C2D_TextParse(&t, measure_, s)) return 0;
  float w = 0, h = 0;
  C2D_TextGetDimensions(&t, scale, scale, &w, &h);
  return w;
}

void C2dPainter::battler(int handle, float x, float y, float scale, bool mirror, float depth) {
  if (!battlers_ || handle < 0) return;
  // Whole pixels and whole-number scales only: no uneven ("mixel") pixels.
  const float s = scale < 1.5f ? 1.0f : std::floor(scale + 0.5f);
  x = std::floor(x);
  y = std::floor(y);
  // citro2d mirrors a negative width in place (it swaps the texture
  // coordinates), so the position stays the left edge.
  C2D_DrawImageAt(battlers_->image(handle), x, y, depth, nullptr, mirror ? -s : s, s);
}

void C2dPainter::battler_shape(int handle, float x, float y, float scale, float depth) {
  if (!battlers_ || handle < 0) return;
  const float s = scale < 1.5f ? 1.0f : std::floor(scale + 0.5f);
  C2D_ImageTint tint;
  C2D_PlainImageTint(&tint, C2D_Color32(255, 255, 255, 255), 200.0f / 255.0f);
  C2D_DrawImageAt(battlers_->image(handle), std::floor(x), std::floor(y), depth, &tint, s, s);
}

void C2dPainter::battler_part(int handle, float x, float y, int sx, int sy, int sw, int sh, bool mirror,
                              float depth) {
  if (!battlers_ || handle < 0) return;
  if (sx < 0) sw += sx, x -= sx, sx = 0;
  if (sy < 0) sh += sy, y -= sy, sy = 0;
  if (sx + sw > 96) sw = 96 - sx;
  if (sy + sh > 96) sh = 96 - sy;
  if (sw <= 0 || sh <= 0) return;
  // Mirrored: the part's columns count from the sprite's right edge.
  const int cx = mirror ? 96 - sx - sw : sx;
  const float tp = static_cast<float>(BattlerCache::kTexPx);
  Tex3DS_SubTexture sub{};
  sub.width = static_cast<u16>(sw);
  sub.height = static_cast<u16>(sh);
  sub.left = cx / tp;
  sub.right = (cx + sw) / tp;
  sub.top = 1.0f - sy / tp;
  sub.bottom = 1.0f - (sy + sh) / tp;
  C2D_Image img{battlers_->texture(handle), &sub};
  x = std::floor(x);
  y = std::floor(y);
  C2D_DrawImageAt(img, x, y, depth, nullptr, mirror ? -1.0f : 1.0f, 1.0f);
}

bool C2dPainter::load_logo(const uint8_t* rec, uint32_t size) {
  if (!rec || size < 4) return false;
  const uint32_t w = rec[0] | (rec[1] << 8), h = rec[2] | (rec[3] << 8);
  if (w == 0 || h == 0 || w > 1024 || h > 1024 || size < 4 + w * h * 4) return false;
  uint32_t tw = 8, th = 8;
  while (tw < w) tw <<= 1;
  while (th < h) th <<= 1;
  if (has_logo_) C3D_TexDelete(&logo_tex_);
  has_logo_ = false;
  if (!C3D_TexInit(&logo_tex_, static_cast<u16>(tw), static_cast<u16>(th), GPU_RGBA8)) return false;
  C3D_TexSetFilter(&logo_tex_, GPU_NEAREST, GPU_NEAREST);
  C3D_TexSetWrap(&logo_tex_, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
  swizzle_rgba8(static_cast<uint32_t*>(logo_tex_.data), tw, th, rec + 4, w, h);
  C3D_TexFlush(&logo_tex_);
  logo_sub_.width = static_cast<u16>(w);
  logo_sub_.height = static_cast<u16>(h);
  logo_sub_.left = 0.0f;
  logo_sub_.right = static_cast<float>(w) / tw;
  logo_sub_.top = 1.0f;
  logo_sub_.bottom = 1.0f - static_cast<float>(h) / th;
  has_logo_ = true;
  return true;
}

void C2dPainter::unload_art() {
  while (art_count_ > 0) C3D_TexDelete(&art_[--art_count_]);
}

bool C2dPainter::load_art(const uint8_t* rec, uint32_t size) {
  unload_art();
  constexpr uint32_t kCount = static_cast<uint32_t>(ui::Art::Count);
  if (!rec || size < 4 + 8 * kCount || (rec[0] | (rec[1] << 8)) != static_cast<int>(kCount)) return false;
  for (uint32_t i = 0; i < kCount; ++i) {
    const uint8_t* e = rec + 4 + 8 * i;
    const uint32_t at = e[0] | (e[1] << 8) | (e[2] << 16) | (static_cast<uint32_t>(e[3]) << 24);
    const uint32_t w = e[4] | (e[5] << 8), h = e[6] | (e[7] << 8);
    if (at + 4 > size || w == 0 || h == 0 || w > 1024 || h > 1024) break;
    const uint32_t colours = rec[at] | (rec[at + 1] << 8);
    if (at + 4 + colours * 4 + w * h > size) break;
    const uint8_t *palette = rec + at + 4, *index = palette + colours * 4;
    uint32_t tw = 8, th = 8;
    while (tw < w) tw <<= 1;
    while (th < h) th <<= 1;
    auto* rgba = static_cast<uint8_t*>(std::malloc(w * h * 4));
    if (!rgba) break;
    for (uint32_t k = 0; k < w * h; ++k) std::memcpy(rgba + k * 4, palette + (index[k] < colours ? index[k] : 0) * 4, 4);
    C3D_Tex& t = art_[i];
    if (!C3D_TexInit(&t, static_cast<u16>(tw), static_cast<u16>(th), GPU_RGBA8)) {
      std::free(rgba);
      break;
    }
    ++art_count_;
    C3D_TexSetFilter(&t, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&t, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    swizzle_rgba8(static_cast<uint32_t*>(t.data), tw, th, rgba, w, h);
    C3D_TexFlush(&t);
    std::free(rgba);
  }
  if (art_count_ == static_cast<int>(kCount)) return true;
  unload_art();
  return false;
}

void C2dPainter::art(ui::Art a, float x, float y, int sx, int sy, int sw, int sh, bool mirror, float depth) {
  const int i = static_cast<int>(a);
  if (i >= art_count_) return;
  const float tw = art_[i].width, th = art_[i].height;
  const Tex3DS_SubTexture sub = {static_cast<u16>(sw), static_cast<u16>(sh), sx / tw, 1.0f - sy / th, (sx + sw) / tw,
                                 1.0f - (sy + sh) / th};
  C2D_DrawImageAt(C2D_Image{&art_[i], &sub}, std::floor(x), std::floor(y), depth, nullptr, mirror ? -1.0f : 1.0f, 1.0f);
}

bool C2dPainter::still_part(uint32_t name, float x, float y, int sx, int sy, int sw, int sh, float depth) {
  return pictures_ && pictures_->draw_part(name, std::floor(x), std::floor(y), sx, sy, sw, sh, depth);
}

bool C2dPainter::picture_size(ui::Picture which, int* w, int* h) {
  if (which != ui::Picture::TitleLogo || !has_logo_) {
    *w = *h = 0;
    return false;
  }
  *w = logo_sub_.width;
  *h = logo_sub_.height;
  return true;
}

void C2dPainter::picture(ui::Picture which, float x, float y, float depth) {
  if (which != ui::Picture::TitleLogo || !has_logo_) return;
  // 1x at whole pixels: the logo was resampled once by the exporter.
  C2D_DrawImageAt(C2D_Image{&logo_tex_, &logo_sub_}, std::floor(x), std::floor(y), depth, nullptr, 1.0f, 1.0f);
}

namespace {

// Next UTF-8 code point; advances s.
uint32_t next_cp(const char*& s) {
  const uint8_t c = static_cast<uint8_t>(*s++);
  if (c < 0x80) return c;
  int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
  uint32_t cp = c & (0x3F >> n);
  while (n-- > 0 && (static_cast<uint8_t>(*s) & 0xC0) == 0x80) cp = (cp << 6) | (static_cast<uint8_t>(*s++) & 0x3F);
  return cp;
}

bool init_tex(C3D_Tex& t, int w, int h, const uint8_t* rgba_bytes, Tex3DS_SubTexture& sub) {
  uint32_t tw = 8, th = 8;
  while (tw < static_cast<uint32_t>(w)) tw <<= 1;
  while (th < static_cast<uint32_t>(h)) th <<= 1;
  if (!C3D_TexInit(&t, static_cast<u16>(tw), static_cast<u16>(th), GPU_RGBA8)) return false;
  C3D_TexSetFilter(&t, GPU_NEAREST, GPU_NEAREST);
  C3D_TexSetWrap(&t, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
  std::memset(t.data, 0, t.size);
  swizzle_rgba8(static_cast<uint32_t*>(t.data), tw, th, rgba_bytes, static_cast<uint32_t>(w), static_cast<uint32_t>(h));
  C3D_TexFlush(&t);
  sub.width = static_cast<u16>(w);
  sub.height = static_cast<u16>(h);
  sub.left = 0.0f;
  sub.right = static_cast<float>(w) / tw;
  sub.top = 1.0f;
  sub.bottom = 1.0f - static_cast<float>(h) / th;
  return true;
}
}  // namespace

bool C2dPainter::has_pixmap(uint64_t key) {
  for (const Slot& sl : slots_)
    if (sl.live && sl.key == key) return true;
  return false;
}

void C2dPainter::put_pixmap(uint64_t key, const ui::px::Image& img) {
  if (img.w <= 0 || img.h <= 0 || img.w > 1024 || img.h > 1024) return;
  Slot* best = nullptr;
  for (Slot& sl : slots_) {
    if (sl.live && sl.key == key) {
      best = &sl;
      break;
    }
    if (!best || (!sl.live && best->live) || (sl.live == best->live && sl.used < best->used)) best = &sl;
  }
  if (best->live) C3D_TexDelete(&best->tex);
  best->live = false;
  static uint8_t bytes[512 * 256 * 4];
  if (static_cast<size_t>(img.w) * img.h * 4 > sizeof bytes) return;
  for (size_t i = 0; i < img.px.size(); ++i) {
    const uint32_t c = img.px[i];
    bytes[i * 4 + 0] = static_cast<uint8_t>(c >> 24);
    bytes[i * 4 + 1] = static_cast<uint8_t>(c >> 16);
    bytes[i * 4 + 2] = static_cast<uint8_t>(c >> 8);
    bytes[i * 4 + 3] = static_cast<uint8_t>(c);
  }
  if (!init_tex(best->tex, img.w, img.h, bytes, best->sub)) return;
  best->key = key;
  best->live = true;
  best->used = ++use_clock_;
}

void C2dPainter::drop_pixmaps() {
  for (Slot& sl : slots_) {
    if (sl.live) C3D_TexDelete(&sl.tex);
    sl.live = false;
  }
}

void C2dPainter::pixmap(uint64_t key, float x, float y, float depth) {
  for (Slot& sl : slots_)
    if (sl.live && sl.key == key) {
      sl.used = ++use_clock_;
      C2D_DrawImageAt(C2D_Image{&sl.tex, &sl.sub}, std::floor(x), std::floor(y), depth, nullptr, 1.0f, 1.0f);
      return;
    }
}

bool C2dPainter::load_ui_pack(const uint8_t* data, size_t size) {
  PackView v;
  if (v.open(data, size, PackKind::Ui) != PackError::None) return false;
  bool any = false;
  const uint32_t names[2] = {fourcc("FNT0"), fourcc("FNT1")};
  for (int i = 0; i < 2; ++i) {
    const PackRecord r = v.find(names[i]);
    if (r) any = load_font(fonts_[i], r.data, r.size) || any;
  }
  return any;
}

bool C2dPainter::load_font(PixFont& f, const uint8_t* rec, uint32_t size) {
  // u16 count, u8 size, u8 ascent, u16 atlas w, u16 atlas h; count x 16:
  // u32 cp, u16 x, u16 y, u8 w, u8 h, s8 ox, s8 oy, u8 advance, u8 0, u16 0; then w*h coverage bytes.
  if (size < 8) return false;
  const int n = rd16(rec), aw = rd16(rec + 4), ah = rd16(rec + 6);
  if (n <= 0 || aw <= 0 || ah <= 0 || aw > 1024 || ah > 1024 || size < 8u + n * 16u + static_cast<uint32_t>(aw * ah))
    return false;
  const uint8_t* cov = rec + 8 + n * 16;
  static uint8_t bytes[1024 * 256 * 4];
  if (static_cast<size_t>(aw) * ah * 4 > sizeof bytes) return false;
  for (int i = 0; i < aw * ah; ++i) {
    bytes[i * 4 + 0] = bytes[i * 4 + 1] = bytes[i * 4 + 2] = 0xFF;
    bytes[i * 4 + 3] = cov[i] ? 0xFF : 0;
  }
  Tex3DS_SubTexture whole{};
  if (!init_tex(f.tex, aw, ah, bytes, whole)) return false;
  uint32_t tw = f.tex.width, th = f.tex.height;
  f.glyphs = new Glyph[n];
  f.count = n;
  f.size = rec[2];
  for (int i = 0; i < n; ++i) {
    const uint8_t* e = rec + 8 + i * 16;
    Glyph& g = f.glyphs[i];
    g.cp = rd32(e);
    const int x = rd16(e + 4), y = rd16(e + 6);
    g.w = e[8];
    const int h = e[9];
    g.ox = static_cast<int8_t>(e[10]);
    g.oy = static_cast<int8_t>(e[11]);
    g.adv = e[12];
    g.sub.width = g.w;
    g.sub.height = static_cast<u16>(h);
    g.sub.left = static_cast<float>(x) / tw;
    g.sub.right = static_cast<float>(x + g.w) / tw;
    g.sub.top = 1.0f - static_cast<float>(y) / th;
    g.sub.bottom = 1.0f - static_cast<float>(y + h) / th;
  }
  f.ok = true;
  return true;
}

const C2dPainter::PixFont* C2dPainter::pixel_font(float scale) const {
  if (!ui::theme().pixel) return nullptr;
  const PixFont& f = fonts_[scale < 0.47f ? 1 : 0];
  if (f.ok) return &f;
  return fonts_[0].ok ? &fonts_[0] : nullptr;
}

const C2dPainter::Glyph* C2dPainter::glyph(const PixFont& f, uint32_t cp) const {
  int lo = 0, hi = f.count - 1;
  while (lo <= hi) {
    const int mid = (lo + hi) / 2;
    if (f.glyphs[mid].cp == cp) return &f.glyphs[mid];
    if (f.glyphs[mid].cp < cp) lo = mid + 1;
    else hi = mid - 1;
  }
  return cp != '?' ? glyph(f, '?') : nullptr;
}

float C2dPainter::pix_width(const PixFont& f, const char* s) const {
  float w = 0, best = 0;
  while (*s) {
    const uint32_t cp = next_cp(s);
    if (cp == '\n') {
      best = w > best ? w : best;
      w = 0;
      continue;
    }
    if (const Glyph* g = glyph(f, cp)) w += g->adv;
  }
  return w > best ? w : best;
}

void C2dPainter::pix_text(const PixFont& f, float x, float y, const char* s, uint32_t rgba, ui::Align a, float depth) {
  C2D_ImageTint tint;
  C2D_PlainImageTint(&tint, col(rgba), 1.0f);
  const char* line = s;
  float yy = std::floor(y);
  while (*line) {
    // one line at a time, so centred and right-aligned text works per line
    const char* end = line;
    while (*end && *end != '\n') ++end;
    char buf[256];
    size_t n = static_cast<size_t>(end - line);
    if (n >= sizeof buf) n = sizeof buf - 1;
    std::memcpy(buf, line, n);
    buf[n] = 0;
    float xx = std::floor(x);
    if (a != ui::Align::Left) {
      const float w = pix_width(f, buf);
      xx = std::floor(a == ui::Align::Center ? x - w / 2 : x - w);
    }
    const char* p = buf;
    while (*p) {
      const Glyph* g = glyph(f, next_cp(p));
      if (!g) continue;
      if (g->w) C2D_DrawImageAt(C2D_Image{const_cast<C3D_Tex*>(&f.tex), &g->sub}, xx + g->ox, yy + g->oy, depth, &tint, 1.0f, 1.0f);
      xx += g->adv;
    }
    yy += f.size + 3;
    line = *end ? end + 1 : end;
  }
}

}  // namespace pif::app
