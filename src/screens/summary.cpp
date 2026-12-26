#include "screens/summary.h"
#include "screens/common.h"
#include "screens/memo.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace pif::screens {

using ui::Align;
using ui::Rect;

namespace {
constexpr int kContentY = 36;
constexpr const char* kStatNames[mon::kStatCount] = {"HP", "Attack", "Defense", "Sp. Atk", "Sp. Def", "Speed"};
constexpr const char* kCategory[3] = {"Physical", "Special", "Status"};

Rect rect(int x, int y, int w, int h) {
  return Rect{static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(w), static_cast<int16_t>(h)};
}

void chip(ui::Painter& p, const mon::MonData& d, uint8_t type, float x, float y, float w = 56,
          float depth = 0.5f) {
  p.rect(x, y, w, 16, ui::type_colour(d.type_hash(type)), depth);
  p.text(x + w / 2, y + 1, d.type_name(type), 0.42f, 0xFFFFFFFF, Align::Center, depth + 0.01f);
}

void label_value(ui::Painter& p, float y, const char* label, const char* value) {
  const ui::Theme& th = ui::theme();
  p.text(12, y, label, 0.45f, th.dim);
  p.text(110, y, value, 0.45f, th.text);
}

// Which part a fused stat leans on (FusedSpecies#calculate_base_stats).
bool head_dominant(int stat) { return stat == mon::kHp || stat == mon::kSpAtk || stat == mon::kSpDef; }
}  // namespace

void SummaryScreen::open(const mon::MonData* data, mon::Party* party, ui::SpriteSource* sprites, int index,
                         const char* trainer, uint32_t trainer_id) {
  data_ = data;
  party_ = party;
  sprites_ = sprites;
  trainer_ = trainer ? trainer : "";
  trainer_id_ = trainer_id;
  tab_ = kInfo;
  picking_ = false;
  select(index);
}

void SummaryScreen::select(int index) {
  if (!party_ || party_->count == 0) return;
  const int by = index < index_ ? -1 : 1;  // an egg has no summary
  for (int i = 0; i < party_->count; ++i, index += by) {
    index_ = (index % party_->count + party_->count) % party_->count;
    if (!mon().egg()) break;
  }
  move_ = -1;
  mon::compose(*data_, mon().body, mon().head, &species_);
  if (tab_ >= tab_count()) tab_ = kInfo;
  drawings_ = !mon().egg() && SpritePicker::choices(sprites_, mon().body, mon().head);
}

void SummaryScreen::enter(ui::Ui& ui) { ui.focus(kTabsId); }

ui::Result SummaryScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  if (!party_ || party_->count == 0) return ui::Result::Pop;
  ui::draw_ground(p, {0, 0, 320, 240});
  if (picking_) {
    party_->mons[index_].sprite = picker_.pick();
    picking_ = false;
  }
  hatting_ = false;

  static const char* const kTabs[5] = {"Info", "Memo", "Stats", "Moves", "Fusion"};
  const int n = tab_count();
  // 5 x 64 x 32 (4 x 80 for an unfused Pokémon, which has no Fusion tab).
  const int new_tab = ui.tabs(kTabsId, rect(0, 0, 320, 32), kTabs, n, tab_);
  if (new_tab != tab_) {
    tab_ = new_tab;
    move_ = -1;
  }

  // Text tabs sit on one card in pixel styles (mock a8).
  if (th.pixel && (tab_ == kInfo || tab_ == kMemo || tab_ == kStats)) ui::draw_card(p, {4, 34, 312, 172}, false);
  switch (tab_) {
    case kInfo: draw_info(ui); break;
    case kMemo: draw_memo_page(ui); break;
    case kStats: draw_stats(ui); break;
    case kMoves: draw_moves(ui); break;
    default: draw_fusion(ui); break;
  }

  // Footer: Back on the left, Pokémon arrows on the right.
  ui::draw_footer(p, {0, 208, 320, 32});
  ui::Style back;
  back.glyph = "B";
  const bool close = ui.button(kBackId, rect(4, 212, 72, 24), "Back", back);
  if (drawings_ && ui.button(kSpriteId, rect(80, 212, 72, 24), "Sprite")) {
    picker_.open(sprites_, mon().body, mon().head, mon().sprite, species_.name, mon().shiny);
    picking_ = true;
    return ui::Result::Push;
  }
  if (hats_ && hats_->allowed(mon()) && ui.button(kHatId, rect(156, 212, 40, 24), "Hat")) {
    hats_->open(data_, sprites_, &party_->mons[index_]);
    hatting_ = true;
    return ui::Result::Push;
  }
  ui::Style l, r;
  l.glyph = "L";
  r.glyph = "R";
  const bool prev = ui.button(kPrevId, rect(232, 212, 42, 24), "<", l);
  const bool next = ui.button(kNextId, rect(276, 212, 42, 24), ">", r);
  char pos[16];
  std::snprintf(pos, sizeof pos, "%d/%d", index_ + 1, party_->count);
  ui::plain_ground_text(p, 214, 217, pos, 0.45f, th.dim, Align::Center);

  // Content gestures: vertical swipe = Pokémon, horizontal = tab.
  const ui::Swipe sw = ui.swipe(rect(0, 32, 320, 176));
  if (close || ui.act(ui::Act::Cancel)) return ui::Result::Pop;
  if (prev || ui.act(ui::Act::PrevPage) || sw == ui::Swipe::Down) {
    ui.consume();
    select(index_ - 1);
  } else if (next || ui.act(ui::Act::NextPage) || sw == ui::Swipe::Up) {
    ui.consume();
    select(index_ + 1);
  } else if (sw == ui::Swipe::Left || sw == ui::Swipe::Right) {
    tab_ = (tab_ + (sw == ui::Swipe::Left ? 1 : n - 1)) % n;
    move_ = -1;
  }
  return ui::Result::Stay;
}

void SummaryScreen::draw_info(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const mon::Pokemon& m = mon();
  char buf[96];
  float y = kContentY + 4;
  label_value(p, y, "Species", species_.name);
  y += 20;
  std::snprintf(buf, sizeof buf, "%s", trainer_);
  label_value(p, y, "Trainer", buf);
  y += 20;
  std::snprintf(buf, sizeof buf, "%05u", static_cast<unsigned>(m.owner_id & 0xFFFF));
  label_value(p, y, "ID No.", buf);
  y += 20;
  label_value(p, y, "Nature", data_->nature_name(m.nature));
  y += 20;
  label_value(p, y, "Ability", data_->ability_name(m.ability));
  y += 18;
  // A long description starts further left, so that it stays inside the frame.
  const char* about = data_->ability_description(m.ability);
  const float width = p.text_width(about, 0.38f);
  p.text(std::max(12.0f, std::min(110.0f, 306.0f - width)), y, about, 0.38f, ui::theme().dim);
  y += 22;
  // EXP to the next level and the bar.
  const uint32_t lo = data_->min_exp(species_.growth, m.level);
  const uint32_t hi = data_->min_exp(species_.growth, m.level + 1);
  if (m.level < data_->max_level() && hi > lo) {
    std::snprintf(buf, sizeof buf, "%lu (next in %lu)", static_cast<unsigned long>(m.exp),
                  static_cast<unsigned long>(hi - (m.exp > hi ? hi : m.exp)));
  } else {
    std::snprintf(buf, sizeof buf, "%lu", static_cast<unsigned long>(m.exp));
  }
  label_value(p, y, "Exp.", buf);
  y += 18;
  const float frac = hi > lo ? static_cast<float>(m.exp - lo) / static_cast<float>(hi - lo) : 1.0f;
  p.rect(110, y, 196, 6, ui::theme().edge);
  p.rect(110, y, 196 * (frac < 0 ? 0 : frac > 1 ? 1 : frac), 6, 0x40A8F0FF);
}

void SummaryScreen::draw_memo_page(ui::Ui& ui) {
  MemoText t;
  write_memo(*data_, maps_, mon(), &t);
  draw_memo(ui.painter(), t, 16, kContentY + 4, 20, 0.5f, 0.5f);
}

void SummaryScreen::draw_stats(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  const mon::Pokemon& m = mon();
  uint8_t up = 0, down = 0;
  data_->nature_stats(m.nature, &up, &down);
  char buf[32];
  for (int k = 0; k < mon::kStatCount; ++k) {
    const float y = kContentY + 4 + k * 26;
    uint32_t c = th.text;
    if (k != mon::kHp && k == up) c = th.up;
    if (k != mon::kHp && k == down) c = th.down;
    p.text(12, y, kStatNames[k], 0.45f, c);
    if (k == mon::kHp)
      std::snprintf(buf, sizeof buf, "%u/%u", m.hp, m.stats[k]);
    else
      std::snprintf(buf, sizeof buf, "%u", m.stats[k]);
    p.text(150, y, buf, 0.45f, th.text, Align::Right);
    // Bar: the species' base stat out of 255.
    p.rect(160, y + 5, 150, 8, th.edge);
    p.rect(160, y + 5, 150.0f * species_.base[k] / 255.0f, 8, c == th.text ? th.ok : c);
  }
}

void SummaryScreen::draw_moves(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  const mon::Pokemon& m = mon();
  char buf[24];
  for (int i = 0; i < mon::kMaxMoves; ++i) {
    const Rect r = rect(8, kContentY + 2 + i * 42, 304, 40);
    mon::MoveInfo mi;
    if (m.moves[i] == mon::kNone16 || !data_->move(m.moves[i], &mi)) {
      ui::draw_panel(p, r);
      p.text(r.x + r.w / 2.0f, r.y + 12, "-", 0.5f, th.dim, Align::Center);
      continue;
    }
    if (ui.button(static_cast<ui::Id>(kMoveId0 + i), r, "")) move_ = (move_ == i) ? -1 : i;
    if (move_ == i) p.outline(r.x, r.y, r.w, r.h, 1, th.text, 0.55f);
    chip(p, *data_, mi.type, r.x + 6, r.y + 12);
    p.text(r.x + 70, r.y + 11, mi.name, 0.5f, th.text);
    std::snprintf(buf, sizeof buf, "PP %u/%u", m.pp[i], mi.pp);
    const bool low = m.pp[i] * 4 <= mi.pp;
    p.text(r.x + r.w - 8, r.y + 11, buf, 0.45f, low ? th.danger : th.text, Align::Right);
  }
}

void SummaryScreen::draw_fusion(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  const mon::BaseSpecies& h = species_.head_data;
  const mon::BaseSpecies& b = species_.body_data;
  char buf[96];
  const float cols[2] = {8, 164};
  const mon::BaseSpecies* parts[2] = {&h, &b};
  const char* titles[2] = {"HEAD", "BODY"};
  for (int c = 0; c < 2; ++c) {
    const mon::BaseSpecies& s = *parts[c];
    const float x = cols[c];
    ui::draw_panel(p, {static_cast<int16_t>(x), static_cast<int16_t>(kContentY), 148, 168});
    p.text(x + 6, kContentY + 4, titles[c], 0.42f, th.accent);
    p.text(x + 6, kContentY + 20, s.name, 0.55f, th.text);
    std::snprintf(buf, sizeof buf, "Name: %s", c == 0 ? s.prefix : s.suffix);
    p.text(x + 6, kContentY + 42, buf, 0.42f, th.dim);
    p.text(x + 6, kContentY + 58, c == 0 ? "First type" : "Second type", 0.42f, th.dim);
    chip(p, *data_, c == 0 ? species_.type1 : species_.type2, x + 6, kContentY + 74);
    int line = 0;
    for (int k = 0; k < mon::kStatCount; ++k) {
      if (head_dominant(k) != (c == 0)) continue;
      std::snprintf(buf, sizeof buf, "%s %u (leads)", kStatNames[k], s.base[k]);
      p.text(x + 6, kContentY + 98 + line * 16, buf, 0.4f, th.text);
      ++line;
    }
  }
}

void SummaryScreen::draw_top(ui::Painter& p) {
  if (!party_ || party_->count == 0) return;
  const ui::Theme& th = ui::theme();
  const mon::Pokemon& m = mon();
  ui::draw_top_sheet(p, 0x101420E0);
  if (th.pixel) ui::draw_picture_frame(p, {4, 12, 200, 200});
  ui::draw_info_frame(p, {206, 12, 190, 200});  // sprite card (mock a4/a8)
  const int handle = mon_picture(sprites_, m);
  if (handle >= 0) p.battler(handle, 8, 16, 2.0f, false, 0.75f);
  draw_sprite_credit(p, sprites_, mon::art_body(m), mon::art_head(m), mon::art_pick(m), 104, th.pixel ? 218 : 212, Align::Center, 0.8f);
  char buf[64];
  const float x = ui::info_text_x();
  p.text(x, 20, mon::display_name(m, species_), 0.75f, th.text, Align::Left, 0.8f);
  std::snprintf(buf, sizeof buf, "Lv. %u", m.level);
  p.text(x, 48, buf, 0.55f, th.text, Align::Left, 0.8f);
  if (m.gender < 2) p.text(x + 70, 48, m.gender ? "\xE2\x99\x80" : "\xE2\x99\x82", 0.55f, m.gender ? 0xF07090FF : 0x5090F0FF, Align::Left, 0.8f);
  if (move_ >= 0) {
    mon::MoveInfo mi;
    if (data_->move(m.moves[move_], &mi)) {
      p.text(x, 76, mi.name, 0.55f, th.accent, Align::Left, 0.8f);
      char pw[8] = "-", ac[8] = "-";
      if (mi.power > 1) std::snprintf(pw, sizeof pw, "%u", mi.power);
      if (mi.accuracy) std::snprintf(ac, sizeof ac, "%u", mi.accuracy);
      std::snprintf(buf, sizeof buf, "Power %s   Accuracy %s", pw, ac);
      p.text(x, 98, buf, 0.45f, th.text, Align::Left, 0.8f);
      p.text(x, 116, kCategory[mi.category < 3 ? mi.category : 2], 0.45f, th.dim, Align::Left, 0.8f);
      // Description, wrapped to the column once per selected move (measuring
      // text is not free on the 3DS: each width is a glyph layout pass).
      const uint32_t key = (static_cast<uint32_t>(index_) << 8) | static_cast<uint32_t>(move_);
      if (key != wrap_key_) {
        wrap_key_ = key;
        wrap_lines_ = 0;
        const char* s = mi.description;
        while (*s && wrap_lines_ < kWrapLines) {
          char* line = wrap_[wrap_lines_];
          int n = 0, last_space = -1;
          while (s[n] && n < kWrapChars - 1) {
            line[n] = s[n];
            line[n + 1] = 0;
            if (s[n] == ' ') last_space = n;
            if (p.text_width(line, 0.42f) > 180 && last_space > 0) {
              n = last_space;
              break;
            }
            ++n;
          }
          line[n] = 0;
          ++wrap_lines_;
          s += n;
          while (*s == ' ') ++s;
        }
      }
      for (int i = 0; i < wrap_lines_; ++i) p.text(x, 138 + 15.0f * i, wrap_[i], 0.42f, th.text, Align::Left, 0.8f);
      return;
    }
  }
  // Above the dim overlay (depth 0.7) like the rest of the inspector.
  chip(p, *data_, species_.type1, x, 76, 56, 0.8f);
  if (species_.type2 != species_.type1) chip(p, *data_, species_.type2, x + 62, 76, 56, 0.8f);
  std::snprintf(buf, sizeof buf, "HP %u/%u", m.hp, m.stats[mon::kHp]);
  p.text(x, 104, buf, 0.5f, th.text, Align::Left, 0.8f);
  const float frac = m.stats[mon::kHp] ? static_cast<float>(m.hp) / m.stats[mon::kHp] : 0;
  p.rect(x, 124, 170, 6, th.edge, 0.8f);
  p.rect(x, 124, 170 * frac, 6, frac > 0.5f ? th.ok : frac > 0.2f ? th.accent : th.danger, 0.8f);
  if (species_.fused()) {
    std::snprintf(buf, sizeof buf, "Head: %s", species_.head_data.name);
    p.text(x, 146, buf, 0.45f, th.dim, Align::Left, 0.8f);
    std::snprintf(buf, sizeof buf, "Body: %s", species_.body_data.name);
    p.text(x, 164, buf, 0.45f, th.dim, Align::Left, 0.8f);
  }
  if (const int w = draw_shiny_stars(p, mon::art_shiny(m), x, 188, 0.8f)) p.text(x + static_cast<float>(w + 4), 186, "Shiny", 0.45f, th.accent, Align::Left, 0.8f);
}

}  // namespace pif::screens
