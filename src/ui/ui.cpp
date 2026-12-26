#include "ui/ui.h"

#include "ui/pixel.h"

namespace pif::ui {

namespace {
int iabs(int v) { return v < 0 ? -v : v; }
}

namespace {
Theme make_style(int style) {
  Theme t;
  t.look = static_cast<Look>(style);
  t.pixel = 1;
  t.header = 24;
  t.radius = 8;
  switch (t.look) {
    case Look::FusionLab:
      // Infinite Fusion's own teal menus (D-062): the DNA-weave ground, glossy
      // capsule buttons and white cards.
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
      t.strong = 0x404048FF;
      break;
    case Look::JohtoTouch:
      // HeartGold's touch menus: a navy ground with a ball lattice, glossy domes, cream cards.
      t.bg = 0x2C3C58FF;
      t.panel = 0xF8F8F0FF;
      t.panel_hi = 0xFFFFFFFF;
      t.pressed = 0xF8E8C0FF;
      t.edge = 0x404858FF;
      t.text = 0x404850FF;
      t.dim = 0x687080FF;
      t.accent = 0xD85020FF;
      t.primary = 0x38B048FF;
      t.danger = 0xE03838FF;
      t.ok = 0x38B048FF;
      t.shadow = 0xD8D0B0FF;
      t.panel_lo = 0xE0E8F0FF;
      t.divider = 0xE0D8C0FF;
      t.mark = 0x3878E0FF;
      t.ground_ink = 0xF8F8F8FF, t.ground_shadow = 0x101828FF;
      t.title_ink = 0xFFFFFFFF, t.title_shadow = 0x801818FF;
      t.plate_ink = 0xFFFFFFFF, t.plate_dim = 0xF0F4F8FF, t.plate_shadow = 0x28405CFF;
      break;
    case Look::KantoClassic:
      // FireRed's windows: framed white boxes on pale stripes, a cursor, blue help boxes.
      t.bg = 0xC8D8E8FF;
      t.panel = 0xF8F8F8FF;
      t.panel_hi = 0xFFFFFFFF;
      t.pressed = 0xF8E8D8FF;
      t.edge = 0x384858FF;
      t.text = 0x404040FF;
      t.dim = 0x607890FF;
      t.accent = 0xD06010FF;
      t.primary = 0x38B048FF;
      t.danger = 0xE04030FF;
      t.ok = 0x38B048FF;
      t.panel_lo = 0xE8F0F8FF;
      t.divider = 0xC8D8E8FF;
      t.mark = 0x3068B0FF;
      t.ground_ink = 0x384048FF, t.ground_shadow = 0xE8F0F8FF;
      t.title_ink = 0xF8F8F8FF, t.title_shadow = 0x203850FF;
      t.plate_ink = 0xF8F8F8FF, t.plate_dim = 0xF0F4F8FF, t.plate_shadow = 0x283858FF;
      break;
    case Look::UnovaSleek:
      // Black and White: dark cards with cut corners, thin lines, no shadows.
      t.bg = 0x1A1C22FF;
      t.panel = 0x2A2D36FF;
      t.panel_hi = 0x343844FF;
      t.pressed = 0x40444EFF;
      t.edge = 0x50545FFF;
      t.text = 0xF8F8F8FF;
      t.dim = 0xA0A4B0FF;
      t.accent = 0x78A8F8FF;
      t.primary = 0x38B048FF;
      t.danger = 0xF87060FF;
      t.ok = 0x58D080FF;
      t.shadow = 0;
      t.panel_lo = 0x202229FF;
      t.divider = 0x3A3E4AFF;
      t.mark = 0x48B0F8FF;
      t.ground_ink = 0xF8F8F8FF, t.ground_shadow = 0;
      t.title_ink = 0xF8F8F8FF, t.title_shadow = 0;
      t.plate_ink = 0xF8F8F8FF, t.plate_dim = 0xA0A4B0FF;
      break;
  }
  if (!t.strong) t.strong = t.text;
  return t;
}
const char* const kStyleNames[kThemeStyles] = {"Fusion Lab", "Johto Touch", "Kanto Classic", "Unova Sleek"};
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

namespace {
// Draws the piece `make` builds, once for each key of a style. The painter forgets
// them all when the style changes.
template <typename Make>
void piece(Painter& p, uint64_t key, int x, int y, float depth, Make make) {
  key ^= static_cast<uint64_t>(g_style) << 56;
  if (!p.has_pixmap(key)) p.put_pixmap(key, make());
  p.pixmap(key, static_cast<float>(x), static_cast<float>(y), depth);
}

bool is(Look l) { return g_theme.look == l; }
bool fusion() { return is(Look::FusionLab); }

// Dark letters on the light buttons of Unova Sleek.
bool light(uint32_t c) { return (c >> 24) * 3 + (c >> 16 & 0xFF) * 6 + (c >> 8 & 0xFF) > 1700; }

int cut_of(int h) { return h >= 50 ? 10 : h >= 34 ? 8 : h >= 24 ? 6 : 4; }
int dome_radius(int h) { return h >= 90 ? 14 : h >= 50 ? 12 : h >= 38 ? 10 : 8; }
}  // namespace

void draw_ground(Painter& p, Rect r) {
  if (!theme().pixel) return p.rect(r.x, r.y, r.w, r.h, theme().bg, 0.1f);
  piece(p, key_of(1, r.x, r.y, r.w, r.h, 0, 0), r.x, r.y, 0.1f, [&] {
    switch (theme().look) {
      case Look::JohtoTouch: return px::ball_ground(r.w, r.h, r.x, r.y);
      case Look::KantoClassic: return px::stripes(r.w, r.h, r.y);
      case Look::UnovaSleek: return px::pinstripes(r.w, r.h, r.x, r.y);
      default: return px::dna_ground(r.w, r.h, r.x, r.y);
    }
  });
}

void draw_capsule(Painter& p, Rect r, uint32_t base, bool selected, bool round_ends, float depth) {
  if (!theme().pixel) {
    p.rect(r.x, r.y, r.w, r.h, base, depth);
    if (selected) p.outline(r.x, r.y, r.w, r.h, theme().focus_w, theme().accent);
    return;
  }
  const int pad = is(Look::KantoClassic) ? 0 : px::kRingPad;
  piece(p, key_of(2, r.w, r.h, round_ends, selected, base, 0), r.x - pad, r.y - pad, depth, [&] {
    switch (theme().look) {
      case Look::JohtoTouch: return px::dome(r.w, r.h, base, dome_radius(r.h), selected);
      case Look::KantoClassic: return px::window_button(r.w, r.h, base, selected);
      case Look::UnovaSleek: return px::chamfer(r.w, r.h, base, cut_of(r.h), selected);
      default: return px::capsule(r.w, r.h, base, selected, round_ends);
    }
  });
}

void draw_card(Painter& p, Rect r, bool selected, uint32_t fill, float depth) {
  const Theme& th = theme();
  if (!fill) fill = th.panel;
  if (!th.pixel) {
    p.rect(r.x, r.y, r.w, r.h, th.panel, depth);
    if (selected) p.outline(r.x, r.y, r.w, r.h, th.focus_w, th.accent);
    return;
  }
  const bool ringed = is(Look::UnovaSleek) || (selected && !is(Look::KantoClassic));
  const int o = ringed ? px::kRingPad : 0;
  piece(p, key_of(3, r.w, r.h, 8, selected, fill, 0), r.x - o, r.y - o, depth, [&] {
    if (is(Look::UnovaSleek)) return px::chamfer(r.w, r.h, fill, cut_of(r.h), selected);
    if (is(Look::KantoClassic))
      return px::window(r.w, r.h, selected && fill == th.panel ? 0xFFF8F0FFu : fill, selected ? 0xF89040FFu : 0xA0B8D0FFu);
    px::CardStyle cs;
    cs.fill = fill;
    if (is(Look::JohtoTouch)) {
      cs.outline = 0x101828FFu;
      cs.lip = fill == th.panel ? 0xE8E0C8FFu : px::shade(fill, .92);
      cs.ring = 0xF8D030FFu, cs.ring_edge = 0x101820FFu;
    }
    return selected ? px::card_selected(r.w, r.h, cs) : px::card(r.w, r.h, cs);
  });
}

void draw_panel(Painter& p, Rect r, bool hi, float depth) {
  const Theme& th = theme();
  if (!th.pixel) return p.rect(r.x, r.y, r.w, r.h, hi ? th.panel_hi : th.panel, depth);
  draw_card(p, r, false, hi ? th.panel_hi : th.panel, depth);
}

void draw_plate(Painter& p, Rect r, bool selected, float depth) {
  const Theme& th = theme();
  if (fusion() || is(Look::UnovaSleek)) return draw_card(p, r, selected, th.panel, depth);
  const bool johto = is(Look::JohtoTouch);
  const uint32_t base = johto ? (selected ? 0xF08838FFu : 0x5898D8FFu) : selected ? 0xF88838FFu : 0x4878C0FFu;
  if (johto) return draw_capsule(p, r, base, selected, true, depth);
  piece(p, key_of(6, r.w, r.h, 0, 0, base, 0), r.x, r.y, depth, [&] { return px::kanto_plate(r.w, r.h, base); });
}

void draw_party_ground(Painter& p) {
  if (!is(Look::KantoClassic)) return draw_ground(p, {0, 0, 320, 240});
  piece(p, key_of(19, 320, 240, 0, 0, 0, 0), 0, 0, 0.1f, [&] { return px::slants(320, 240, 8, 0x304860FFu, 0x2A4058FFu); });
}

void party_ground_text(Painter& p, float x, float y, const char* s, float scale, uint32_t classic, Align a) {
  if (is(Look::KantoClassic)) return p.text_ds(x, y, s, scale, 0xF8F8F8FFu, 0x182838FFu, a);
  ground_text(p, x, y, s, scale, classic, a);
}

void draw_empty_plate(Painter& p, Rect r) {
  if (fusion()) return;
  if (is(Look::UnovaSleek)) return draw_card(p, r, false, 0x202229FFu);
  const bool johto = is(Look::JohtoTouch);
  draw_slot(p, r, johto ? 12 : 6, 0, johto ? 0x5870A0FFu : 0x5878A0FFu, 0.3f);
}

float info_text_x() { return fusion() ? 212 : 215; }

void draw_picture_frame(Painter& p, Rect r, float depth) {
  const Theme& th = theme();
  if (!th.pixel) return;
  if (fusion() || is(Look::KantoClassic)) return draw_card(p, r, false, fusion() ? 0xFFFFFFFFu : th.panel_lo, depth);
  piece(p, key_of(7, r.w, r.h, 0, 0, 0, 0), r.x, r.y, depth,
        [&] { return is(Look::JohtoTouch) ? px::meadow(r.w, r.h) : px::disc(r.w, r.h); });
}

void draw_info_frame(Painter& p, Rect r, float depth) {
  if (is(Look::JohtoTouch) || is(Look::KantoClassic)) draw_card(p, r, false, 0, depth);
}

void draw_hp_plate(Painter& p, Rect r, bool mine, bool alone, bool pointed, float depth) {
  switch (theme().look) {
    case Look::FusionLab: return draw_capsule(p, r, pointed ? 0xB84848FFu : 0x404C58FFu, pointed, false, depth);
    case Look::KantoClassic: {
      const uint32_t fill = pointed ? 0xF8D0A0FFu : 0xF8F8D8FFu;
      return piece(p, key_of(8, r.w, r.h, mine, alone, fill, 0), r.x - px::kTailX, r.y, depth,
                   [&] { return px::callout(r.w, r.h, !mine, alone, fill); });
    }
    default: break;
  }
  // Slanted, from the edge of the screen.
  const bool johto = is(Look::JohtoTouch);
  const int x = mine ? r.x - r.h / 2 : 0, w = (mine ? 400 : r.x + r.w + r.h / 2) - x;
  const uint32_t fill = johto ? (pointed ? 0xF8D0A0FFu : 0xF8F8E0FFu) : pointed ? 0x803030E8u : 0x101218D7u;
  piece(p, key_of(8, w, r.h, mine, 0, fill, 0), x, r.y, depth,
        [&] { return px::slant_plate(w, r.h, !mine, fill, johto ? 0x404040FFu : 0); });
  if (!johto) p.rect(static_cast<float>(x), r.y, static_cast<float>(w), 1, 0xF8F8F8FFu, depth + 0.001f);
}

Ink draw_message(Painter& p, Rect r, bool battle, float depth) {
  const Theme& th = theme();
  switch (th.look) {
    case Look::JohtoTouch:
      piece(p, key_of(9, r.w, r.h, 0, 0, 0, 0), r.x, r.y, depth, [&] { return px::gold_box(r.w, r.h); });
      return {0x505058FFu, 0xD0D0C8FFu, false};
    case Look::KantoClassic:
      if (!battle) break;
      piece(p, key_of(9, 400, 240 - r.y, 0, 0, 0, 0), 0, r.y, depth, [&] { return px::dark_box(400, 240 - r.y); });
      return {0xF8F8F8FFu, 0x102838FFu, true};
    case Look::UnovaSleek:
      p.rect(0, r.y, 400, static_cast<float>(240 - r.y), 0x101218DCu, depth);
      p.rect(0, r.y, 400, 1, 0xF8F8F8FFu, depth + 0.001f);
      p.rect(0, static_cast<float>(r.y + 1), 400, 1, 0x606470FFu, depth + 0.001f);
      return {0xF8F8F8FFu, 0, true};
    default: break;
  }
  draw_card(p, r, false, th.panel, depth);
  return {th.strong, th.shadow, false};
}

uint32_t hp_tone(int hp, int total) {
  return total <= 0 || hp * 2 > total ? 0x58D080FFu : hp * 5 > total ? 0xF8E038FFu : 0xF85838FFu;
}

void draw_hp_bar(Painter& p, float x, float y, float w, int hp, int total, float depth) {
  const float f = total > 0 ? static_cast<float>(hp) / static_cast<float>(total) : 0.0f;
  const uint32_t c = hp_tone(hp, total);
  const int fill = hp > 0 ? (w * f < 1 ? 1 : static_cast<int>(w * f)) : 0;
  if (is(Look::UnovaSleek)) {
    p.rect(x, y, w, 3, 0x40444EFFu, depth);
    p.rect(x, y, static_cast<float>(fill), 3, c, depth + 0.001f);
    return;
  }
  p.rect(x - 15, y - 1, w + 16, 6, 0x404040FFu, depth);
  p.text(x - 14, y - 4, "HP", 0.4f, 0xF8B030FFu, Align::Left, depth + 0.001f);
  p.rect(x, y, w, 4, 0x506858FFu, depth + 0.001f);
  p.rect(x, y, static_cast<float>(fill), 4, px::shade(c, .75), depth + 0.002f);
  p.rect(x, y, static_cast<float>(fill), 3, c, depth + 0.003f);
}

void draw_type_tag(Painter& p, int x, int y, int w, const char* name, uint32_t colour, float depth) {
  const uint32_t dark = px::shade(colour, .55);
  p.rect(static_cast<float>(x + 1), static_cast<float>(y), static_cast<float>(w - 2), 13, dark, depth);
  p.rect(static_cast<float>(x), static_cast<float>(y + 1), static_cast<float>(w), 11, dark, depth);
  p.rect(static_cast<float>(x + 1), static_cast<float>(y + 1), static_cast<float>(w - 2), 11, colour, depth + 0.001f);
  p.rect(static_cast<float>(x + 2), static_cast<float>(y + 1), static_cast<float>(w - 4), 1, px::shade(colour, 1.2), depth + 0.002f);
  p.text_ds(x + w / 2.0f, static_cast<float>(y), name, 0.38f, 0xFFFFFFFFu, dark, Align::Center, depth + 0.003f);
}

void draw_cursor(Painter& p, int x, int y, float depth) {
  piece(p, key_of(16, 0, 0, 0, 0, 0, 0), x, y, depth, [] { return px::arrow(); });
}

void draw_icon(Painter& p, px::Icon i, int x, int y, float depth) {
  piece(p, key_of(10, static_cast<int>(i), 0, 0, 0, 0, 0), x, y, depth, [&] { return px::icon(i); });
}

void draw_orb(Painter& p, int cx, int cy, uint32_t base, bool selected, float depth) {
  constexpr int kHalf = px::kOrbPx / 2 + px::kRingPad;
  piece(p, key_of(11, selected, 0, 0, 0, base, 0), cx - kHalf, cy - kHalf, depth, [&] { return px::orb(base, selected); });
}

void draw_slot(Painter& p, Rect r, int radius, uint32_t fill, uint32_t edge, float depth) {
  piece(p, key_of(17, r.w, r.h, radius, 0, fill, edge), r.x, r.y, depth, [&] { return px::slot(r.w, r.h, radius, fill, edge); });
}

void draw_red_end_card(Painter& p, Rect r, bool selected, float depth) {
  const int o = selected ? px::kRingPad : 0;
  piece(p, key_of(18, r.w, r.h, selected, 0, 0, 0), r.x - o, r.y - o, depth, [&] {
    px::CardStyle cs;
    cs.outline = 0x101828FFu, cs.lip = 0xD0D4DCFFu, cs.r = 10;
    cs.left = 63, cs.left_fill = 0xE83838FFu, cs.left_lip = 0xA82838FFu;
    cs.ring = 0xF8D030FFu, cs.ring_edge = 0x101820FFu;
    return selected ? px::card_selected(r.w, r.h, cs) : px::card(r.w, r.h, cs);
  });
}

void draw_party_ball(Painter& p, int x, int y, int state) {
  const bool johto = is(Look::JohtoTouch);
  const uint32_t edge = johto ? 0x101820FFu : 0x000000FFu, empty = johto ? 0x3A4660FFu : 0x2C3038FFu;
  piece(p, key_of(12, state, 0, 0, 0, edge, empty), x, y, 0.3f, [&] { return px::party_ball(state, edge, empty); });
}

void draw_fight_oval(Painter& p, Rect r, bool selected, float depth) {
  piece(p, key_of(13, r.w, r.h, selected, 0, 0, 0), r.x, r.y, depth, [&] { return px::fight_oval(r.w, r.h, selected); });
}

void draw_label(Painter& p, float cx, float cy, const char* s, uint32_t base, bool big, float depth) {
  // Wherever the letters are missing, the text font.
  uint32_t ink = 0xFFFFFFFFu, shadow = px::shade(base, .45);
  if (is(Look::KantoClassic)) ink = 0x404040FFu, shadow = 0xD0D0C8FFu;
  if (is(Look::UnovaSleek) && light(base)) ink = 0x1A1C22FFu, shadow = 0;
  if (!px::label_ok(s, big)) {
    if (big && px::label_ok(s)) return draw_label(p, cx, cy, s, base, false, depth);
    return p.text_ds(cx, cy - 6, s, 0.5f, ink, shadow, Align::Center, depth);
  }
  uint32_t h = 0x811c9dc5u;
  int n = 0;
  for (const char* c = s; *c; ++c, ++n) h = (h ^ static_cast<uint8_t>(*c)) * 0x01000193u;
  const uint64_t key = key_of(14, n, big, 0, 0, h, ink ^ (shadow << 1)) ^ static_cast<uint64_t>(g_style) << 56;
  int w = 0, hh = 0;
  px::label_size(s, big, &w, &hh);
  if (!p.has_pixmap(key)) p.put_pixmap(key, px::label(s, ink, shadow, big));
  p.pixmap(key, cx - w / 2, cy - hh / 2, depth);
}

void ground_text(Painter& p, float x, float y, const char* s, float scale, uint32_t classic, Align a, float depth) {
  if (!theme().pixel) return p.text(x, y, s, scale, classic, a, depth);
  p.text_ds(x, y, s, scale, theme().ground_ink, theme().ground_shadow, a, depth);
}

void plain_ground_text(Painter& p, float x, float y, const char* s, float scale, uint32_t fusion_ink, Align a, float depth) {
  if (fusion()) return p.text(x, y, s, scale, fusion_ink, a, depth);
  ground_text(p, x, y, s, scale, fusion_ink, a, depth);
}

void button_text(Painter& p, float x, float y, const char* s, float scale, uint32_t base, uint32_t fusion_shadow, Align a,
                 float depth, uint32_t ink) {
  uint32_t shadow = fusion_shadow;
  switch (theme().look) {
    case Look::FusionLab: break;
    case Look::JohtoTouch: shadow = px::shade(base, .45); break;
    case Look::KantoClassic: ink = base == kDisabled ? 0xA0A8B0FFu : 0x404040FFu, shadow = 0xD0D0C8FFu; break;
    case Look::UnovaSleek:
      ink = base == kDisabled ? 0x1A1C22FFu : light(base) ? 0x1A1C22FFu : ink;
      shadow = 0;
      break;
  }
  p.text_ds(x, y, s, scale, ink, shadow, a, depth);
}

int button_text_y(Rect r) {
  if (is(Look::KantoClassic)) return r.y + (r.h - px::window_line(r.h)) / 2 - 6;
  if (is(Look::UnovaSleek)) return r.y + r.h / 2 - 6;
  return r.y + (r.h - 3) / 2 - 6;
}

void draw_top_sheet(Painter& p, uint32_t classic_shade, float depth) {
  if (!theme().pixel) return p.rect(0, 0, 400, 240, classic_shade, depth);
  piece(p, key_of(5, 400, 240, 0, 0, 0, 0), 0, 0, depth, [&] {
    switch (theme().look) {
      case Look::JohtoTouch: return px::ball_sheet(400, 240, 0xF8F0D0FFu, 0xEFE4C0FFu);
      case Look::KantoClassic: return px::stripes(400, 240);
      case Look::UnovaSleek: return px::pinstripes(400, 240);
      default: return px::lattice(400, 240);
    }
  });
}

void draw_top_plain(Painter& p, float depth) {
  if (fusion()) return p.rect(0, 0, 400, 240, 0xC8DCE0FFu, depth);
  draw_top_sheet(p, 0, depth);
}

void draw_top_title(Painter& p, const char* title) {
  const Theme& th = theme();
  if (is(Look::UnovaSleek)) {
    const int w = static_cast<int>(p.text_width(title, 0.5f)) + 26;
    p.rect(0, 0, 400, 20, 0x0C0D10FFu, 0.75f);
    p.rect(0, 20, 400, 1, 0x606470FFu, 0.75f);
    piece(p, key_of(15, w, 20, 0, 0, 0, 0), 0, 0, 0.76f, [&] { return px::slant_plate(w, 20, true, 0xF8F8F8FFu, 0); });
    return p.text(6, 4, title, 0.5f, 0x1A1C22FFu, Align::Left, 0.8f);
  }
  const bool johto = is(Look::JohtoTouch);
  p.rect(0, 0, 400, 20, fusion() ? 0x587890FFu : johto ? 0xE83838FFu : 0x385878FFu, 0.75f);
  if (!fusion()) p.rect(0, 0, 400, 1, johto ? 0xF87070FFu : 0x5880A8FFu, 0.751f);
  p.rect(0, 20, 400, 1, fusion() ? 0x3A5668FFu : th.title_shadow, 0.75f);
  p.text_ds(6, 4, title, 0.5f, th.title_ink, th.title_shadow, Align::Left, 0.8f);
}

void draw_bar_title(Painter& p, const char* title) {
  p.rect(0, 0, 320, 20, 0x385878FFu, 0.2f);
  p.rect(0, 0, 320, 1, 0x5880A8FFu, 0.21f);
  p.rect(0, 20, 320, 1, 0x203850FFu, 0.2f);
  p.text_ds(8, 4, title, 0.5f, 0xF8F8F8FFu, 0x203850FFu);
}

void draw_corner_title(Painter& p, const char* title, int w) {
  piece(p, key_of(15, w, 19, 0, 0, 0, 0), 0, 0, 0.2f, [&] { return px::slant_plate(w, 19, true, 0xF8F8F8FFu, 0); });
  p.text(8, 3, title, 0.5f, 0x1A1C22FFu);
}

void draw_footer(Painter& p, Rect r, float depth) {
  const Theme& th = theme();
  if (!th.pixel) return p.rect(r.x, r.y, r.w, r.h, th.panel, depth);
  struct Bar {
    uint32_t fill, line, rim;
  };
  static constexpr Bar kBars[kThemeStyles] = {{0x0E5A60FFu, 0x083C40FFu, 0x3A8C90FFu},   // a light rim under a dark line
                                              {0x18243AFFu, 0x5870A0FFu, 0x18243AFFu},
                                              {0xA0B8D0FFu, 0x384858FFu, 0xC8D8E8FFu},
                                              {0x0C0D10FFu, 0x606470FFu, 0x0C0D10FFu}};
  const Bar& b = kBars[static_cast<int>(th.look)];
  p.rect(r.x, r.y, r.w, r.h, b.fill, depth);
  // A bar along the top of the screen has its line below.
  const bool header = r.y == 0 && !fusion();
  const float y = header ? static_cast<float>(r.y + r.h - 1) : static_cast<float>(r.y);
  p.rect(r.x, y, r.w, 1, b.line, depth);
  p.rect(r.x, header ? y - 1 : y + 1, r.w, 1, b.rim, depth);
}

uint32_t button_colour(const Style& s) {
  if (s.disabled) return kDisabled;
  if (s.colour) return s.colour;
  if (s.primary) return 0x38B858FFu;
  if (s.glyph && s.glyph[0] == 'B' && !s.glyph[1]) return 0x6A7880FFu;  // back / cancel
  return 0x4888D8FFu;
}

namespace {
uint32_t tab_colour(bool current) {
  switch (theme().look) {
    case Look::JohtoTouch: return current ? 0xE07028FFu : 0x50688CFFu;
    case Look::UnovaSleek: return current ? 0x3878E0FFu : 0x2A2D36FFu;
    default: return current ? 0x4878A0FFu : 0x305878FFu;
  }
}
}  // namespace

bool Ui::button(Id id, Rect r, const char* label, const Style& s) {
  add(id, r);
  const Theme& th = theme();
  const Touch& t = in_.touch;
  const bool down = !s.disabled && pressed_inside(r);
  if (th.pixel) {
    const bool sel = focus_ == id;
    if (s.ghost) {
      // nothing drawn: the caller paints the hint
    } else if (s.plate && (!down || !fusion())) {
      draw_plate(*p_, r, sel);
    } else if (!label || !*label) {
      draw_card(*p_, r, sel, down ? th.pressed : th.panel);
    } else {
      uint32_t base = button_colour(s);
      if (down) base = px::shade(base, .85);
      draw_capsule(*p_, r, base, sel, r.h >= 32);
      float tx = r.x + r.w / 2.0f;
      const auto ty = static_cast<float>(button_text_y(r));
      if (s.glyph && is(Look::KantoClassic)) {  // the cursor is on the left
        p_->text(r.x + r.w - 8, ty + 1, s.glyph, 0.4f, th.dim, Align::Right);
      } else if (s.glyph) {
        p_->text(r.x + 8, ty + 1, s.glyph, 0.4f, is(Look::UnovaSleek) && light(base) ? 0x1A1C22C0u : 0xFFFFFFC0u);
        tx += 4;
      }
      button_text(*p_, tx, ty, label, 0.5f, base, px::shade(base, .4), Align::Center, 0.4f, s.disabled ? 0xE8ECECFFu : 0xFFFFFFFFu);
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
      const auto ty = static_cast<float>(button_text_y(cr));
      if (is(Look::KantoClassic)) {
        const bool narrow = cr.w < 40;  // the frame needs the room
        const Rect wr = narrow ? Rect{static_cast<int16_t>(cr.x - 2), cr.y, static_cast<int16_t>(cr.w + 4), cr.h} : cr;
        draw_card(*p_, wr, sel && focus_ == id, sel ? th.panel : 0xC0D0E0FFu);
        p_->text(wr.x + wr.w / 2.0f, narrow ? ty + 1 : ty, labels[i], narrow ? 0.4f : 0.5f, sel ? th.text : th.dim, Align::Center, 0.4f);
        continue;
      }
      const uint32_t base = tab_colour(sel);
      draw_capsule(*p_, cr, base, sel && focus_ == id, cr.h >= 32);
      button_text(*p_, cr.x + cr.w / 2.0f, ty, labels[i], 0.5f, base, px::shade(base, .4), Align::Center, 0.4f,
                  sel ? 0xFFFFFFFFu : 0xC8D8E8FFu);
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
