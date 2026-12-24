#include "ui/ui.h"

#include "ui/pixel.h"

namespace pif::ui {

namespace {
int iabs(int v) { return v < 0 ? -v : v; }
}

namespace {
Theme make_style(int style) {
  (void)style;  // one style for now; Johto Touch, Kanto Classic and Unova Sleek come later
  // 0: Fusion Lab (D-062), Infinite Fusion's own teal menus as 1x pixel art:
  // the DNA-weave ground, glossy capsule buttons and white cards from ui::px,
  // the game's Power Green bitmap font.
  Theme t;
  t.pixel = 1;
  t.bg = 0x48C0C8FF;
  t.panel = 0xF8F8F8FF;
  t.panel_hi = 0xFFFFFFFF;
  t.pressed = 0xD8F0F0FF;
  t.edge = 0x0E5A60FF;
  t.text = 0x484850FF;
  t.dim = 0x6A7880FF;
  t.accent = 0xE08830FF;
  t.primary = 0x38B858FF;
  t.danger = 0xE04848FF;
  t.ok = 0x38B858FF;
  t.radius = 8;
  t.header = 24;
  return t;
}
const char* const kStyleNames[kThemeStyles] = {"Fusion Lab"};
int g_style = 0;
Theme g_theme = make_style(0);
}  // namespace

const Theme& theme() { return g_theme; }
void set_theme_style(int style) {
  g_style = style >= 0 && style < kThemeStyles ? style : 0;
  g_theme = make_style(g_style);
}
int theme_style() { return g_style; }
const char* theme_style_name(int style) { return style >= 0 && style < kThemeStyles ? kStyleNames[style] : ""; }

uint32_t type_colour(uint32_t h) {
  struct Entry {
    const char* name;
    uint32_t rgba;
  };
  // The conventional type colours.
  static const Entry kTypes[] = {
      {"NORMAL", 0xA8A878FF}, {"FIGHTING", 0xC03028FF}, {"FLYING", 0xA890F0FF}, {"POISON", 0xA040A0FF},
      {"GROUND", 0xE0C068FF}, {"ROCK", 0xB8A038FF},     {"BUG", 0xA8B820FF},    {"GHOST", 0x705898FF},
      {"STEEL", 0xB8B8D0FF},  {"FIRE", 0xF08030FF},     {"WATER", 0x6890F0FF},  {"GRASS", 0x78C850FF},
      {"ELECTRIC", 0xF8D030FF}, {"PSYCHIC", 0xF85888FF}, {"ICE", 0x98D8D8FF},   {"DRAGON", 0x7038F8FF},
      {"DARK", 0x705848FF},   {"FAIRY", 0xEE99ACFF}};
  for (const Entry& e : kTypes) {
    uint32_t x = 0x811c9dc5u;
    for (const char* s = e.name; *s; ++s) x = (x ^ static_cast<uint8_t>(*s)) * 0x01000193u;
    if (x == h) return e.rgba;
  }
  return 0x68A090FF;
}

void Ui::begin(const InputFrame& in, Painter& p) {
  in_ = in;
  p_ = &p;
  consumed_ = false;
  focus_set_ = false;
  prev_count_ = count_;
  for (int i = 0; i < count_; ++i) prev_ids_[i] = ids_[i];
  count_ = 0;
  if (in_.touch.landed) capture_ = kNoId;
}

void Ui::add(Id id, Rect r) {
  if (count_ >= kMaxWidgets) return;
  ids_[count_] = id;
  rects_[count_] = r;
  ++count_;
  // Touching a widget focuses it (rule 3): stylus and buttons share a place.
  if (in_.touch.held && !in_.touch.dragging && r.contains(in_.touch.land_x, in_.touch.land_y)) {
    if (capture_ == kNoId) capture_ = id;
    if (capture_ == id) focus_ = id;
  }
}

namespace {
SoundHook g_sound_hook = nullptr;
void* g_sound_user = nullptr;
NamedSoundHook g_named_hook = nullptr;
void* g_named_user = nullptr;
}  // namespace

void set_sound_hook(SoundHook fn, void* user) {
  g_sound_hook = fn;
  g_sound_user = user;
}

void play_ui_sound(UiSound s) {
  if (g_sound_hook) g_sound_hook(s, g_sound_user);
}

void set_named_sound_hook(NamedSoundHook fn, void* user) {
  g_named_hook = fn;
  g_named_user = user;
}

void play_named_sound(const char* name, bool jingle) {
  if (g_named_hook) g_named_hook(name, jingle, g_named_user);
}

bool Ui::pressed_inside(Rect r) const {
  const Touch& t = in_.touch;
  return (t.landed && r.contains(t.x, t.y)) || (t.held && r.contains(t.land_x, t.land_y) && r.contains(t.x, t.y));
}

namespace {
uint64_t key_of(uint32_t kind, int a, int b, int c, int d, uint32_t e, uint32_t f) {
  uint64_t h = 0xcbf29ce484222325ull;
  const uint32_t v[7] = {kind, static_cast<uint32_t>(a), static_cast<uint32_t>(b), static_cast<uint32_t>(c),
                         static_cast<uint32_t>(d), e, f};
  for (uint32_t x : v)
    for (int i = 0; i < 4; ++i) h = (h ^ ((x >> (i * 8)) & 0xFF)) * 0x100000001b3ull;
  return h;
}
}  // namespace

void draw_ground(Painter& p, Rect r) {
  if (!theme().pixel) return p.rect(r.x, r.y, r.w, r.h, theme().bg, 0.1f);
  const uint64_t k = key_of(1, r.x, r.y, r.w, r.h, 0, 0);
  if (!p.has_pixmap(k)) p.put_pixmap(k, px::dna_ground(r.w, r.h, r.x, r.y));
  p.pixmap(k, r.x, r.y, 0.1f);
}

void draw_capsule(Painter& p, Rect r, uint32_t base, bool selected, bool round_ends, float depth) {
  if (!theme().pixel) {
    p.rect(r.x, r.y, r.w, r.h, base, depth);
    if (selected) p.outline(r.x, r.y, r.w, r.h, theme().focus_w, theme().accent);
    return;
  }
  const uint64_t k = key_of(2, r.w, r.h, round_ends, selected, base, 0);
  if (!p.has_pixmap(k)) p.put_pixmap(k, px::capsule(r.w, r.h, base, selected, round_ends));
  p.pixmap(k, r.x - px::kRingPad, r.y - px::kRingPad, depth);
}

void draw_card(Painter& p, Rect r, bool selected, uint32_t fill, float depth) {
  if (!theme().pixel) {
    p.rect(r.x, r.y, r.w, r.h, theme().panel, depth);
    if (selected) p.outline(r.x, r.y, r.w, r.h, theme().focus_w, theme().accent);
    return;
  }
  px::CardStyle cs;
  cs.fill = fill;
  const uint64_t k = key_of(3, r.w, r.h, cs.r, selected, fill, 0);
  if (!p.has_pixmap(k)) p.put_pixmap(k, selected ? px::card_selected(r.w, r.h, cs) : px::card(r.w, r.h, cs));
  const int o = selected ? px::kRingPad : 0;
  p.pixmap(k, r.x - o, r.y - o, depth);
}

void draw_panel(Painter& p, Rect r, bool hi, float depth) {
  const Theme& th = theme();
  if (!th.pixel) return p.rect(r.x, r.y, r.w, r.h, hi ? th.panel_hi : th.panel, depth);
  draw_card(p, r, false, hi ? 0xFFFFFFFFu : 0xF8F8F8FFu, depth);
}

void ground_text(Painter& p, float x, float y, const char* s, float scale, uint32_t classic, Align a, float depth) {
  if (!theme().pixel) return p.text(x, y, s, scale, classic, a, depth);
  p.text_ds(x, y, s, scale, 0xFFFFFFFFu, 0x0E5A60FFu, a, depth);
}

void draw_top_sheet(Painter& p, uint32_t classic_shade) {
  if (!theme().pixel) return p.rect(0, 0, 400, 240, classic_shade, 0.7f);
  const uint64_t k = key_of(5, 400, 240, 0, 0, 0, 0);
  if (!p.has_pixmap(k)) p.put_pixmap(k, px::lattice(400, 240));
  p.pixmap(k, 0, 0, 0.7f);
}

void draw_top_title(Painter& p, const char* title) {
  p.rect(0, 0, 400, 20, 0x587890FFu, 0.75f);
  p.rect(0, 20, 400, 1, 0x3A5668FFu, 0.75f);
  p.text_ds(6, 4, title, 0.5f, 0xFFFFFFFFu, 0x3A5668FFu, Align::Left, 0.8f);
}

void draw_footer(Painter& p, Rect r, float depth) {
  const Theme& th = theme();
  if (!th.pixel) return p.rect(r.x, r.y, r.w, r.h, th.panel, depth);
  // Deep teal bar with a light top rim, as in the Fusion Lab mocks.
  p.rect(r.x, r.y, r.w, r.h, 0x0E5A60FFu, depth);
  p.rect(r.x, r.y, r.w, 1, 0x083C40FFu, depth);
  p.rect(r.x, r.y + 1, r.w, 1, 0x3A8C90FFu, depth);
}

uint32_t button_colour(const Style& s) {
  if (s.disabled) return 0x98A8ACFFu;
  if (s.colour) return s.colour;
  if (s.primary) return 0x38B858FFu;
  if (s.glyph && s.glyph[0] == 'B' && !s.glyph[1]) return 0x6A7880FFu;  // back / cancel
  return 0x4888D8FFu;
}

bool Ui::button(Id id, Rect r, const char* label, const Style& s) {
  add(id, r);
  const Theme& th = theme();
  const Touch& t = in_.touch;
  const bool down = !s.disabled && pressed_inside(r);
  if (th.pixel) {
    const bool sel = focus_ == id;
    if (s.ghost) {
      // nothing drawn: the caller paints the hint
    } else if (!label || !*label) {
      draw_card(*p_, r, sel, down ? th.pressed : th.panel);
    } else {
      uint32_t base = button_colour(s);
      if (down) base = px::shade(base, .85);
      draw_capsule(*p_, r, base, sel, r.h >= 32);
      const uint32_t sh = px::shade(base, .4);
      float tx = r.x + r.w / 2.0f;
      const float ty = r.y + (r.h - 3) / 2 - 6;
      if (s.glyph) {
        p_->text(r.x + 8, ty + 1, s.glyph, 0.4f, 0xFFFFFFC0u);
        tx += 4;
      }
      p_->text_ds(tx, ty, label, 0.5f, s.disabled ? 0xE8ECECFFu : 0xFFFFFFFFu, sh, Align::Center, 0.4f);
    }
  } else {
    uint32_t bg = s.primary ? th.primary : th.panel;
    if (s.disabled) bg = th.panel;
    if (down) bg = th.pressed;
    p_->rect(r.x, r.y, r.w, r.h, bg);
    if (th.border > 0) p_->outline(r.x, r.y, r.w, r.h, static_cast<float>(th.border), th.edge);
    if (focus_ == id) p_->outline(r.x, r.y, r.w, r.h, th.focus_w, th.accent);
    const uint32_t fg = s.disabled ? th.dim : th.text;
    float tx = r.x + r.w / 2.0f;
    if (s.glyph) {
      p_->text(r.x + 4, r.y + r.h / 2.0f - 6, s.glyph, 0.4f, th.dim);
      tx += 4;
    }
    p_->text(tx, r.y + r.h / 2.0f - 7, label, 0.5f, fg, Align::Center);
  }
  if (s.disabled) return false;
  bool hit = false;
  if (t.released && t.tap && capture_ == id && r.contains(t.x, t.y)) hit = true;
  if (!consumed_ && focus_ == id && in_.act == Act::Confirm) hit = true;
  if (hit) {
    consumed_ = true;
    play_ui_sound(UiSound::Decision);
  }
  return hit;
}

int Ui::tabs(Id id, Rect r, const char* const* labels, int n, int current) {
  if (n <= 0) return current;
  add(id, r);
  const Theme& th = theme();
  const Touch& t = in_.touch;
  const int w = r.w / n;
  int next = current;
  if (t.released && t.tap && capture_ == id && r.contains(t.x, t.y)) next = (t.x - r.x) / w;
  if (!consumed_ && focus_ == id && (in_.act == Act::Left || in_.act == Act::Right)) {
    next = (current + (in_.act == Act::Left ? n - 1 : 1)) % n;
    consumed_ = true;
  }
  if (next < 0) next = 0;
  if (next >= n) next = n - 1;
  for (int i = 0; i < n; ++i) {
    const Rect tr{static_cast<int16_t>(r.x + i * w), r.y, static_cast<int16_t>(i == n - 1 ? r.w - i * w : w), r.h};
    const bool sel = i == next;
    if (th.pixel) {
      const Rect cr{static_cast<int16_t>(tr.x + 3), static_cast<int16_t>(tr.y + 3), static_cast<int16_t>(tr.w - 6),
                    static_cast<int16_t>(tr.h - 6)};
      const uint32_t base = sel ? 0x4878A0FFu : 0x305878FFu;
      draw_capsule(*p_, cr, base, sel && focus_ == id, cr.h >= 32);
      p_->text_ds(cr.x + cr.w / 2.0f, cr.y + (cr.h - 3) / 2 - 6, labels[i], 0.5f, sel ? 0xFFFFFFFFu : 0xC8D8E8FFu,
                  px::shade(base, .4), Align::Center, 0.4f);
      continue;
    }
    p_->rect(tr.x, tr.y, tr.w, tr.h, sel ? th.panel_hi : th.panel);
    if (sel) p_->rect(tr.x, tr.y + tr.h - 3, tr.w, 3, th.accent);
    p_->text(tr.x + tr.w / 2.0f, tr.y + tr.h / 2.0f - 7, labels[i], 0.5f, sel ? th.text : th.dim, Align::Center);
  }
  if (focus_ == id && !th.pixel) p_->outline(r.x, r.y, r.w, r.h, th.focus_w, th.accent);
  return next;
}

Swipe Ui::swipe(Rect r) const {
  const Touch& t = in_.touch;
  return t.released && r.contains(t.land_x, t.land_y) ? t.swipe : Swipe::None;
}

Id Ui::neighbour(Id from, Act a) const {
  if (a != Act::Up && a != Act::Down && a != Act::Left && a != Act::Right) return kNoId;
  int fi = -1;
  for (int i = 0; i < count_; ++i)
    if (ids_[i] == from) fi = i;
  if (fi < 0) return count_ > 0 ? ids_[0] : kNoId;
  const bool vertical = a == Act::Up || a == Act::Down;
  const bool forward = a == Act::Down || a == Act::Right;
  // Along the move [a0, a1) and across it [c0, c1).
  struct Span {
    int a0, a1, c0, c1;
  };
  auto span = [&](Rect r) {
    return vertical ? Span{r.y, r.y + r.h, r.x, r.x + r.w} : Span{r.x, r.x + r.w, r.y, r.y + r.h};
  };
  const Span f = span(rects_[fi]);
  auto gap = [&](const Span& s) { return forward ? s.a0 - f.a1 : f.a0 - s.a1; };
  auto side = [&](const Span& s) {  // how far apart sideways; 0 or less when they share some width
    return s.c0 >= f.c1 ? s.c0 - f.c1 + 1 : s.c1 <= f.c0 ? f.c0 - s.c1 + 1 : 0;
  };
  // What a button faces comes first: the nearest row (or column) that shares
  // some of its width, and there the one most in line with it. So a wide button
  // never jumps over the smaller ones under it.
  constexpr int kOverlap = 4, kSameRow = 8;
  int nearest = 1 << 30;
  for (int i = 0; i < count_; ++i) {
    const Span s = span(rects_[i]);
    if (i != fi && gap(s) >= -kOverlap && side(s) == 0) nearest = gap(s) < nearest ? gap(s) : nearest;
  }
  Id best = kNoId;
  int best_score = 1 << 30;
  const bool facing = nearest < 1 << 30;
  for (int i = 0; i < count_; ++i) {
    const Span s = span(rects_[i]);
    if (i == fi || gap(s) < -kOverlap) continue;
    int score;
    if (facing) {
      if (side(s) != 0 || gap(s) > nearest + kSameRow) continue;
      // Going back where the last move came from beats being in line.
      if (from == move_to_ && ids_[i] == move_from_ && a == move_back_) return ids_[i];
      score = iabs(s.c0 + s.c1 - f.c0 - f.c1);
    } else {
      // Nothing straight ahead: up and down still reach the next row (a footer
      // under the other column); left and right stay in their row.
      if (!vertical) continue;
      score = gap(s) * 2 + side(s);
    }
    if (score < best_score) {
      best_score = score;
      best = ids_[i];
    }
  }
  return best;
}

void Ui::end() {
  if (in_.touch.released) capture_ = kNoId;
  // Keep focus on something that exists this frame.
  bool found = false;
  for (int i = 0; i < count_; ++i) found = found || ids_[i] == focus_;
  if (!found && count_ > 0 && !focus_set_) focus_ = ids_[0];
  if (consumed_) return;
  const Act a = in_.act;
  if (a == Act::Up || a == Act::Down || a == Act::Left || a == Act::Right) {
    const Id n = neighbour(focus_, a);
    if (n != kNoId && n != focus_) {
      move_from_ = focus_;
      move_to_ = n;
      move_back_ = a == Act::Up ? Act::Down : a == Act::Down ? Act::Up : a == Act::Left ? Act::Right : Act::Left;
      focus_ = n;
      play_ui_sound(UiSound::Cursor);
    }
  }
}

}  // namespace pif::ui
