#include "screens/pokedex.h"

#include <cctype>
#include <cmath>
#include <cstring>

#include "screens/common.h"
#include "ui/wrap.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

namespace {
const char* const kTabs[2] = {"Seen", "Owned"};

// Part of a name, whatever its case.
bool contains(const char* s, const char* want) {
  for (; *s; ++s) {
    int i = 0;
    while (want[i] && std::tolower(static_cast<unsigned char>(s[i])) == std::tolower(static_cast<unsigned char>(want[i]))) ++i;
    if (!want[i]) return true;
  }
  return false;
}

// FusedSpecies: both are the halves' average, rounded down.
int average(int head, int body) { return (head + body) / 2; }
}  // namespace

void PokedexScreen::start(const mon::MonData* data, const world::GameState* gs, const mon::DexPack* texts,
                          ui::SpriteSource* sprites, CryFn cry, void* user) {
  data_ = data;
  gs_ = gs;
  texts_ = texts;
  sprites_ = sprites;
  cry_ = cry;
  user_ = user;
  rng_.state = gs->play_seconds * 2654435761u | 1u;
  search_[0] = 0;
  tab_ = cursor_ = scroll_ = 0;
  page_ = only_ = have_ = false;
  next_ = nullptr;
  text_ = mon::DexText{};
  line_n_ = 0;
  seen_ = gs->dex_seen_count();
}

void PokedexScreen::open(const mon::MonData* data, const world::GameState* gs, const mon::DexPack* texts,
                         ui::SpriteSource* sprites, CryFn cry, void* user) {
  start(data, gs, texts, sprites, cry, user);
  fill();
}

void PokedexScreen::open_entry(const mon::MonData* data, const world::GameState* gs, const mon::DexPack* texts,
                               ui::SpriteSource* sprites, uint32_t species, uint8_t pick, CryFn cry, void* user) {
  start(data, gs, texts, sprites, cry, user);
  list_.assign(1, species);
  only_ = page_ = true;
  select();
  pick_ = pick;
  load_text(0);
}

void PokedexScreen::fill() {
  list_.clear();
  char* end = nullptr;
  const unsigned long number = std::strtoul(search_, &end, 10);
  const bool by_number = search_[0] && end && !*end;
  mon::Species s;
  for (uint32_t id = 1; id < world::GameState::kDexIds; ++id) {
    if (!(tab_ ? gs_->dex_owned(id) : gs_->dex_seen(id))) continue;
    if (by_number ? id != number : search_[0] && !(mon::compose_id(*data_, id, &s) && contains(s.name, search_))) continue;
    list_.push_back(id);
  }
  cursor_ = scroll_ = 0;
  select();
}

void PokedexScreen::select() {
  have_ = !list_.empty() && mon::compose_id(*data_, selected(), &sp_);
  pick_ = 0;
}

void PokedexScreen::set_cursor(int c, ui::Ui& ui) {
  const int n = count();
  if (n == 0) return;
  cursor_ = c < 0 ? 0 : c >= n ? n - 1 : c;
  if (cursor_ < scroll_) scroll_ = cursor_;
  if (cursor_ >= scroll_ + kRows) scroll_ = cursor_ - kRows + 1;
  select();
  if (!page_) ui.focus(static_cast<ui::Id>(kRow0 + (cursor_ - scroll_)));
}

void PokedexScreen::load_text(int which) {
  text_ = mon::DexText{};
  wrap_ = true;
  if (!have_ || !texts_ || !gs_->dex_owned(selected())) return;
  uint8_t picks[255];
  int n = sprites_ && sp_.fused() ? sprites_->alternates(sp_.body, sp_.head, picks, static_cast<int>(sizeof picks)) : 0;
  if (n > static_cast<int>(sizeof picks)) n = static_cast<int>(sizeof picks);
  texts_->text(sp_, pick_, picks, n, which, rng_, &text_);
}

void PokedexScreen::show_page(ui::Ui& ui) {
  page_ = true;
  load_text(0);
  ui.focus(kEntryId);
  if (cry_ && have_) cry_(selected(), user_);
}

void PokedexScreen::enter(ui::Ui& ui) {
  if (page_) show_page(ui);
  else ui.focus(static_cast<ui::Id>(count() ? kRow0 : kTabsId));
}

ui::Result PokedexScreen::update(ui::Ui& ui) {
  if (!gs_ || !data_) return ui::Result::Pop;
  if (next_ == &keyboard_) {  // back from the search
    std::snprintf(search_, sizeof search_, "%s", keyboard_.text());
    fill();
    ui.focus(static_cast<ui::Id>(count() ? kRow0 : kSearchId));
  } else if (next_ == &picker_ && pick_ != picker_.pick()) {
    pick_ = picker_.pick();
    load_text(0);
  }
  next_ = nullptr;
  ui::draw_ground(ui.painter(), {0, 0, 320, 240});
  return page_ ? update_page(ui) : update_list(ui);
}

ui::Result PokedexScreen::update_list(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  const int n = count();
  const int tab = ui.tabs(kTabsId, rect_of(0, 0, 320, 30), kTabs, 2, tab_);
  if (tab != tab_) {
    tab_ = tab;
    fill();
    return ui::Result::Stay;
  }
  const ui::Id f = ui.focused();
  if (f >= kRow0 && f < kRow0 + kRows && n > 0 && (ui.act(Act::Up) || ui.act(Act::Down))) {
    const bool up = ui.act(Act::Up);
    if (up && cursor_ == 0) {
      ui.consume();
      ui.focus(kTabsId);
    } else if (up || cursor_ + 1 < n) {
      ui.consume();
      set_cursor(cursor_ + (up ? -1 : 1), ui);
    }
  }
  const ui::Swipe sw = ui.swipe(rect_of(0, 32, 320, 168));

  if (n == 0) ui::ground_text(p, 160, 100, search_[0] ? "Nothing found." : "Nothing here yet.", 0.5f, th.dim, Align::Center);
  else ui::draw_card(p, {4, 34, 312, 168}, false, ui::theme().panel, 0.4f);
  mon::Species s;
  for (int k = 0; k < kRows && scroll_ + k < n; ++k) {
    const int c = scroll_ + k;
    const uint32_t id = list_[static_cast<size_t>(c)];
    const ui::Id wid = static_cast<ui::Id>(kRow0 + k);
    const bool was = c == cursor_;
    char left[64];
    std::snprintf(left, sizeof left, "%03u  %s", static_cast<unsigned>(id), mon::compose_id(*data_, id, &s) ? s.name : "???");
    const char* right = tab_ == 0 && gs_->dex_owned(id) ? "Owned" : nullptr;
    bool hit;
    if (th.pixel) {
      hit = pixel_list_row(ui, wid, row_rect(k), was, left, right, k + 1 < kRows && c + 1 < n && c + 1 != cursor_, 0xE04848FFu);
    } else {
      const ui::Rect r = row_rect(k);
      hit = ui.button(wid, r, "");
      p.text(r.x + 8, r.y + 7, left, 0.5f, th.text, Align::Left, 0.55f);
      if (right) p.text(r.x + r.w - 8, r.y + 7, right, 0.5f, th.dim, Align::Right, 0.55f);
      if (was) p.rect(r.x, r.y, 3, r.h, th.accent, 0.56f);
    }
    if (ui.focused() == wid && c != cursor_) {
      cursor_ = c;
      select();
    }
    if (hit && (was || ui.input().act == Act::Confirm)) {
      ui.consume();
      show_page(ui);
      return ui::Result::Stay;
    }
  }
  pixel_scrollbar(p, 302, 40, 156, scroll_, kRows, n);

  ui::draw_footer(p, {0, 204, 320, 36});
  ui::Style back, find, l, r;
  back.glyph = "B";
  find.glyph = "X";
  l.glyph = "L";
  r.glyph = "R";
  l.disabled = cursor_ == 0;
  r.disabled = cursor_ + 1 >= n;
  if (ui.button(kBackId, rect_of(4, 208, 84, 28), search_[0] ? "Show all" : "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    if (!search_[0]) return ui::Result::Pop;
    search_[0] = 0;
    const uint32_t at = selected();
    fill();
    set_cursor(0, ui);
    for (int i = 0; i < count(); ++i)
      if (list_[static_cast<size_t>(i)] == at) set_cursor(i, ui);
    return ui::Result::Stay;
  }
  if (ui.button(kSearchId, rect_of(94, 208, 84, 28), "Search", find) || ui.act(Act::Alt)) {
    ui.consume();
    keyboard_.open("Name or number?", "", 0, 12);
    next_ = &keyboard_;
    return ui::Result::Push;
  }
  const bool prev = ui.button(kPrevId, rect_of(194, 208, 58, 28), "<", l), more = ui.button(kNextId, rect_of(258, 208, 58, 28), ">", r);
  if (prev || ui.act(Act::PrevPage) || sw == ui::Swipe::Down) {
    ui.consume();
    set_cursor(cursor_ - kRows, ui);
  } else if (more || ui.act(Act::NextPage) || sw == ui::Swipe::Up) {
    ui.consume();
    const int to = cursor_ + kRows;
    if (to < n) scroll_ = scroll_ + kRows <= n - kRows ? scroll_ + kRows : n > kRows ? n - kRows : 0;
    set_cursor(to, ui);
  }
  return ui::Result::Stay;
}

ui::Result PokedexScreen::update_page(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  ui::draw_card(p, {4, 4, 312, 198}, false, ui::theme().panel, 0.25f);
  const bool owned = gs_->dex_owned(selected());
  if (wrap_) {
    wrap_ = false;
    const char* s = !owned                 ? "Catch one to read its entry."
                    : text_.entry.empty() ? "No entry: these packs were made before the Pok\xC3\xA9""dex. Convert the game again to add them."
                                          : text_.entry.c_str();
    line_n_ = ui::wrap_text(p, s, 0.5f, 288, &lines_[0][0], kLineChars, kLines);
  }
  for (int i = 0; i < line_n_; ++i) p.text(16, 14 + 17.0f * i, lines_[i], 0.5f, th.text, Align::Left, 0.55f);
  char line[96];
  if (!text_.author.empty()) {
    std::snprintf(line, sizeof line, "Entry: %s", text_.author.c_str());
    p.text(16, 178, line, 0.45f, th.dim, Align::Left, 0.55f);
  }
  if (text_.generated || text_.count > 1) {
    if (text_.generated) std::snprintf(line, sizeof line, "Another");
    else std::snprintf(line, sizeof line, "Entry %d/%d", text_.index + 1, text_.count);
    ui::Style st;
    st.glyph = "Y";
    if (ui.button(kEntryId, rect_of(218, 170, 90, 26), line, st) || ui.act(Act::Aux)) {
      ui.consume();
      load_text(text_.index + 1);
    }
  }

  ui::draw_footer(p, {0, 204, 320, 36});
  ui::Style back, l, r;
  back.glyph = "B";
  if (ui.button(kBackId, rect_of(4, 208, 84, 28), only_ ? "Close" : "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    if (only_) return ui::Result::Pop;
    page_ = false;
    set_cursor(cursor_, ui);
    return ui::Result::Stay;
  }
  if (have_ && SpritePicker::choices(sprites_, sp_.body, sp_.head)) {
    ui::Style x;
    x.glyph = "X";
    if (ui.button(kSpriteId, rect_of(94, 208, 84, 28), "Sprites", x) || ui.act(Act::Alt)) {
      ui.consume();
      picker_.open(sprites_, sp_.body, sp_.head, pick_, sp_.name);
      next_ = &picker_;
      return ui::Result::Push;
    }
  }
  if (only_) return ui::Result::Stay;
  l.glyph = "L";
  r.glyph = "R";
  l.disabled = cursor_ == 0;
  r.disabled = cursor_ + 1 >= count();
  const ui::Swipe sw = ui.swipe(rect_of(0, 0, 320, 200));
  const bool prev = ui.button(kPrevId, rect_of(194, 208, 58, 28), "<", l) || ui.act(Act::PrevPage) || ui.act(Act::Up) || sw == ui::Swipe::Right;
  const bool more = ui.button(kNextId, rect_of(258, 208, 58, 28), ">", r) || ui.act(Act::NextPage) || ui.act(Act::Down) || sw == ui::Swipe::Left;
  const int to = cursor_ + (more ? 1 : prev ? -1 : 0);
  if (prev || more) ui.consume();
  if (to != cursor_ && to >= 0 && to < count()) {
    const ui::Id keep = ui.focused();
    set_cursor(to, ui);
    show_page(ui);
    ui.focus(keep);
  }
  return ui::Result::Stay;
}

void PokedexScreen::draw_top(ui::Painter& p) {
  const ui::Theme& th = ui::theme();
  ui::draw_top_sheet(p, 0x101420E0);
  char line[96];
  const float kX = ui::info_text_x();
  std::snprintf(line, sizeof line, "Seen %d   Owned %d", seen_, gs_ ? gs_->dex_owned_count() : 0);
  if (!only_) p.text(kX, 220, line, 0.45f, th.dim, Align::Left, 0.8f);
  if (th.pixel) ui::draw_picture_frame(p, {4, 12, 200, 200});
  ui::draw_info_frame(p, {206, 12, 190, 200});
  if (!have_) return;
  const int h = sprites_ ? sprites_->battler(sp_.body, sp_.head, pick_) : -1;
  if (h >= 0) p.battler(h, 8, 16, 2.0f, false, 0.75f);
  draw_sprite_credit(p, sprites_, sp_.body, sp_.head, pick_, 104, th.pixel ? 218 : 212, Align::Center, 0.8f);
  std::snprintf(line, sizeof line, "No. %03u", static_cast<unsigned>(sp_.id));
  p.text(kX, 14, line, 0.5f, th.dim, Align::Left, 0.8f);
  p.text(kX, 30, sp_.name, 0.7f, th.text, Align::Left, 0.8f);
  if (sp_.fused()) {
    std::snprintf(line, sizeof line, "Head: %s", sp_.head_data.name);
    p.text(kX, 170, line, 0.45f, th.dim, Align::Left, 0.8f);
    std::snprintf(line, sizeof line, "Body: %s", sp_.body_data.name);
    p.text(kX, 186, line, 0.45f, th.dim, Align::Left, 0.8f);
  }
  if (!gs_->dex_owned(sp_.id)) {
    p.text(kX, 56, "????? Pok\xC3\xA9mon", 0.5f, th.text, Align::Left, 0.8f);
    return;
  }
  if (page_ && !text_.category.empty()) {
    std::snprintf(line, sizeof line, "%s Pok\xC3\xA9mon", text_.category.c_str());
    p.text(kX, 56, line, 0.5f, th.text, Align::Left, 0.8f);
  }
  float x = kX;
  for (int k = 0; k < (sp_.type2 != sp_.type1 ? 2 : 1); ++k, x += 64) {
    const uint8_t t = k ? sp_.type2 : sp_.type1;
    p.rect(x, 82, 60, 16, ui::type_colour(data_->type_hash(t)), 0.8f);
    p.text(x + 30, 83, data_->type_name(t), 0.42f, 0xFFFFFFFFu, Align::Center, 0.81f);
  }
  const int dm = average(sp_.head_data.height, sp_.body_data.height), hg = average(sp_.head_data.weight, sp_.body_data.weight);
  const int inches = static_cast<int>(std::lround(dm / 10.0 / 0.0254));
  std::snprintf(line, sizeof line, "Height %d.%d m  (%d'%02d\")", dm / 10, dm % 10, inches / 12, inches % 12);
  p.text(kX, 112, line, 0.45f, th.text, Align::Left, 0.8f);
  std::snprintf(line, sizeof line, "Weight %d.%d kg  (%.1f lbs)", hg / 10, hg % 10, hg / 10.0 / 0.45359);
  p.text(kX, 130, line, 0.45f, th.text, Align::Left, 0.8f);
}

}  // namespace pif::screens
