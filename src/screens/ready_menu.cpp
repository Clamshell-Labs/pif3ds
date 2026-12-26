#include "screens/ready_menu.h"

#include <algorithm>
#include <cstring>

#include "core/symbol.h"
#include "screens/bag.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

bool ReadyMenuScreen::open(world::GameState* gs, const world::ScriptData* items, const mon::MonData* data, PartyScreen* party) {
  gs_ = gs;
  items_ = items;
  data_ = data;
  picked_ = 0;
  slot_ = wrapped_ = -1;
  n_ = 0;
  panel_.reset();
  const auto by_name = [](const Entry& a, const Entry& b) { return std::strcmp(a.name, b.name) < 0; };
  for (int i = 0; i < gs->party.count; ++i) {
    uint32_t moves[mon::kMaxMoves];
    const int n = party->field_moves_of(i, moves);
    for (int k = 0; k < n; ++k) {
      mon::MoveInfo mi;
      if (data->move(data->move_by_hash(moves[k]), &mi)) list_[n_++] = {moves[k], i, mi.name};
    }
  }
  std::stable_sort(list_, list_ + n_, by_name);
  const int first = n_;
  for (int i = 0; i < gs->registered_count; ++i) {
    uint32_t item = gs->registered[i];
    if (item == symbol_hash("EXPALL") && gs->item_quantity(item) <= 0) item = symbol_hash("EXPALLOFF");
    const char* name = items->item_name(item);
    if (gs->item_quantity(item) > 0 && BagScreen::can_register(item)) list_[n_++] = {item, -1, name ? name : "???"};
  }
  std::stable_sort(list_ + first, list_ + n_, by_name);
  return n_ > 0;
}

void ReadyMenuScreen::enter(ui::Ui& ui) { ui.focus(kRow0); }

const char* ReadyMenuScreen::user(int slot) const {
  static char name[mon::kNicknameBytes + 40];
  const mon::Pokemon& m = gs_->party.mons[slot];
  mon::Species sp;
  mon::compose(*data_, m.body, m.head, &sp);
  std::snprintf(name, sizeof name, "%s", mon::display_name(m, sp));
  return name;
}

ui::Result ReadyMenuScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  if (!gs_ || n_ == 0) return ui::Result::Pop;
  ui::draw_ground(p, {0, 0, 320, 240});
  ui::ground_text(p, 8, 9, "Use what?", 0.5f, ui::theme().accent);
  char count[16];
  int pick = panel_.update(ui, kRow0, n_, 0, [&](int i, const char** left, const char** right) {
    *left = list_[i].name;
    if (list_[i].slot >= 0) {
      *right = user(list_[i].slot);
    } else if (gs_->item_quantity(list_[i].what) > 1) {
      std::snprintf(count, sizeof count, "x%d", gs_->item_quantity(list_[i].what));
      *right = count;
    }
  });
  ui::draw_footer(p, {0, 204, 320, 36});
  ui::Style back, use;
  back.glyph = "B";
  use.primary = true;
  if (ui.button(kBackId, rect_of(8, 208, 96, 28), "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    return ui::Result::Pop;
  }
  if (ui.button(kUseId, rect_of(216, 208, 96, 28), "Use", use)) pick = panel_.cursor();
  if (pick < 0) return ui::Result::Stay;
  ui.consume();
  picked_ = list_[pick].what;
  slot_ = list_[pick].slot;
  return ui::Result::Pop;
}

void ReadyMenuScreen::draw_top(ui::Painter& p) {
  const ui::Theme& th = ui::theme();
  ui::draw_top_sheet(p, 0x101420E0);
  if (th.pixel) {
    ui::draw_top_title(p, "Ready Menu");
    ui::draw_card(p, {8, 30, 384, 120}, false, ui::theme().panel, 0.75f);
  } else {
    p.text(12, 8, "Ready Menu", 0.5f, th.accent, Align::Left, 0.8f);
  }
  const int c = panel_.cursor();
  if (c >= n_) return;
  const Entry& e = list_[c];
  if (wrapped_ != c) {
    wrapped_ = c;
    world::ScriptData::ItemInfo info;
    mon::MoveInfo mi;
    const char* text = "";
    if (e.slot >= 0 && data_->move(data_->move_by_hash(e.what), &mi)) text = mi.description;
    else if (items_->item_info(e.what, &info)) text = info.description;
    wrap_n_ = ui::wrap_text(p, text, 0.5f, 356, &wrap_[0][0], 112, 5);
  }
  p.text(20, 40, e.name, 0.6f, th.text, Align::Left, 0.8f);
  if (e.slot >= 0) p.text(380, 42, user(e.slot), 0.5f, th.dim, Align::Right, 0.8f);
  for (int i = 0; i < wrap_n_; ++i) p.text(20, 64 + 16.0f * i, wrap_[i], 0.5f, th.text, Align::Left, 0.8f);
}

}  // namespace pif::screens
