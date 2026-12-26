#include "screens/party.h"
#include "screens/memo.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

void PartyScreen::open(const mon::MonData* data, mon::Party* party, ui::SpriteSource* sprites, SummaryScreen* summary,
                       const char* trainer, uint32_t trainer_id, Mode mode, const char* prompt) {
  data_ = data;
  party_ = party;
  sprites_ = sprites;
  summary_ = summary;
  trainer_ = trainer ? trainer : "";
  trainer_id_ = trainer_id;
  mode_ = mode;
  prompt_ = prompt ? prompt : "";
  cursor_ = 0;
  chosen_ = -1;
  moving_ = -1;
  naming_ = -1;
  flying_ = quick_ = 0;
  quick_on_ = false;
  relearning_ = hatting_ = false;
  sheet_ = false;
  teaching_ = mon::kNone16;
  msg_.clear();
}

void PartyScreen::enter(ui::Ui& ui) { ui.focus(static_cast<ui::Id>(kCard0 + cursor_)); }

// HiddenMoveHandlers::CanUseMove :FLASH: BADGE_FOR_FLASH is 1.
bool PartyScreen::can_flash() const {
  if (!gs_ || !data_ || !party_ || mode_ != Mode::Browse || !gs_->dark_map || gs_->flash_used || !gs_->badges) return false;
  if (cursor_ < 0 || cursor_ >= party_->count) return false;
  const uint16_t flash = data_->move_by_hash(symbol_hash("FLASH"));
  for (uint16_t m : party_->mons[cursor_].moves)
    if (flash != mon::kNone16 && m == flash) return !party_->mons[cursor_].egg();
  return false;
}

int PartyScreen::field_moves(uint32_t* out) const {
  if (!gs_ || !data_ || !party_ || mode_ != Mode::Browse || cursor_ < 0 || cursor_ >= party_->count) return 0;
  const mon::Pokemon& m = party_->mons[cursor_];
  int n = 0;
  for (uint16_t known : m.moves)
    for (const char* name : {"FLY", "TELEPORT", "DIG", "FLASH"}) {
      const uint32_t move = symbol_hash(name);
      const bool here = move == symbol_hash("FLASH") ? can_flash() : move == symbol_hash("DIG") || (town_map_ && town_map_->ready());
      if (known != mon::kNone16 && known == data_->move_by_hash(move) && !m.egg() && here) out[n++] = move;
    }
  return n;
}

ui::Result PartyScreen::use_move(uint32_t move) {
  sheet_ = false;
  if (move == symbol_hash("FLASH")) {
    const mon::Pokemon& m = party_->mons[cursor_];
    mon::Species sp;
    mon::compose(*data_, m.body, m.head, &sp);
    char text[96];
    std::snprintf(text, sizeof text, "%s used Flash!", mon::display_name(m, sp));
    msg_.show(text);
    gs_->flash_used = true;
    return ui::Result::Stay;
  }
  const bool dig = move == symbol_hash("DIG");
  if (const char* why = dig ? world::dig_problem(*gs_) : world::fly_problem(*gs_)) {
    msg_.show(why);
    return ui::Result::Stay;
  }
  if (dig) {
    gs_->field_move = {move, cursor_, 0, 0, 0};
    return ui::Result::Pop;
  }
  flying_ = move;
  town_map_->open(TownMapScreen::Mode::Fly, move == symbol_hash("FLY") ? "Fly to where?" : "Teleport to where?");
  return ui::Result::Push;
}

ui::Result PartyScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  if (!party_ || !data_) return ui::Result::Pop;
  if (flying_) {  // back from the town map
    world::TownMap::Place to;
    const uint32_t move = flying_;
    flying_ = 0;
    if (town_map_->chosen(&to)) {
      gs_->field_move = {move, cursor_, to.map, to.fly_x, to.fly_y};
      return ui::Result::Pop;
    }
  }
  if (relearning_ || hatting_) {  // back from Change moves or the hat
    relearning_ = hatting_ = false;
    ui.focus(static_cast<ui::Id>(kCard0 + cursor_));
  }
  if (naming_ >= 0) {  // back from the keyboard
    mon::Species sp;
    if (naming_ < party_->count && mon::compose(*data_, party_->mons[naming_].body, party_->mons[naming_].head, &sp))
      mon::set_nickname(&party_->mons[naming_], sp, keyboard_.text());
    naming_ = -1;
    ui.focus(static_cast<ui::Id>(kCard0 + cursor_));
  }
  ui::draw_party_ground(p);
  if (quick_) {
    const uint32_t move = quick_;
    quick_ = 0;
    if (const ui::Result r = use_move(move); r != ui::Result::Stay) return r;
  }
  if (msg_.active()) {
    msg_.update(ui);
    return ui::Result::Stay;
  }
  if (quick_on_) return ui::Result::Pop;
  const char* header = mode_ == Mode::Choose ? prompt_ : (moving_ >= 0 ? "Move to where?" : "Pok\xC3\xA9mon");
  ui::party_ground_text(p, 8, 5, header, 0.5f, th.accent);

  // Cards. While the action sheet is up only it takes input.
  // Its row of field moves takes the third row's place, so the cards move up
  // for a Pokémon there.
  uint32_t moves[mon::kMaxMoves];
  const int n_moves = sheet_ ? field_moves(moves) : 0;
  uint16_t forgotten;
  const bool can_change = sheet_ && !party_->mons[cursor_].egg() && mon::remembered_moves(*data_, party_->mons[cursor_], &forgotten, 1) > 0;
  const bool can_hat = sheet_ && hats_ && hats_->allowed(party_->mons[cursor_]);
  const int n_extra = n_moves + can_change + can_hat;
  const bool columns = kanto();  // its row of field moves has a place of its own
  const int first_row = !columns && n_extra > 0 && cursor_ >= 4 ? 1 : 0;
  for (int i = 0; i < party_->count; ++i) {
    const int row = (i >> 1) - first_row;
    if (!columns && n_extra > 0 && (row < 0 || row > 1)) continue;
    const ui::Rect r = card_rect(i - 2 * first_row);
    const ui::Id id = static_cast<ui::Id>(kCard0 + i);
    bool hit = false;
    if (!sheet_) {
      hit = ui.button(id, r, "", mon_card_style());
      if (ui.focused() == id) cursor_ = i;
    } else {
      ui::draw_plate(p, r, i == cursor_);
    }
    if (i == moving_) p.outline(r.x, r.y, r.w, r.h, 2, th.primary, 0.6f);
    draw_mon_card(p, *data_, party_->mons[i], r, sprites_);
    if (!hit) continue;
    cursor_ = i;
    if (mode_ == Mode::Choose) {
      chosen_ = i;
      return ui::Result::Pop;
    }
    if (moving_ >= 0) {
      if (moving_ != i) {
        const mon::Pokemon t = party_->mons[i];
        party_->mons[i] = party_->mons[moving_];
        party_->mons[moving_] = t;
      }
      moving_ = -1;
      return ui::Result::Stay;
    }
    sheet_ = true;
    ui.focus(kSummaryId);
    return ui::Result::Stay;
  }

  for (int i = party_->count; i < mon::kPartySize && n_extra == 0; ++i) ui::draw_empty_plate(p, card_rect(i));

  if (columns && n_extra == 0) {
    const char* what = moving_ >= 0 ? "Move it to where?" : sheet_ ? "Do what with this" : mode_ == Mode::Choose ? "Choose one." : "Choose a";
    ui::draw_card(p, {6, 120, 145, 78}, false);
    p.text_ds(16, 130, what, 0.5f, th.text, th.shadow);
    if (moving_ < 0 && (sheet_ || mode_ != Mode::Choose)) p.text_ds(16, 146, sheet_ ? "Pok\xC3\xA9mon?" : "Pok\xC3\xA9mon.", 0.5f, th.text, th.shadow);
  }

  // Footer: the action sheet, or Back.
  ui::draw_footer(p, {0, 204, 320, 36});
  if (sheet_) {
    // A fifth button, Take, while the Pokémon holds an item.
    const bool holds = gs_ && party_->mons[cursor_].item != 0;
    const int x0 = holds ? 6 : 4, bw = holds ? 60 : 75, step = holds ? 62 : 79;
    if (holds && ui.button(kTakeId, rect_of(x0 + 3 * step, 208, bw, 28), "Take")) {  // pbTakeItemFromPokemon
      mon::Pokemon& m = party_->mons[cursor_];
      mon::Species sp;
      mon::compose(*data_, m.body, m.head, &sp);
      char text[128];
      if (gs_->add_item(data_->item_hash(m.item), 1)) {
        std::snprintf(text, sizeof text, "Received the %s from %s.", data_->item_name(m.item), mon::display_name(m, sp));
        m.item = 0;
      } else {
        std::snprintf(text, sizeof text, "The Bag is full. The Pok\xC3\xA9mon's item could not be removed.");
      }
      msg_.show(text);
      sheet_ = false;
      ui.focus(static_cast<ui::Id>(kCard0 + cursor_));
      return ui::Result::Stay;
    }
    const bool egg = party_->mons[cursor_].egg();
    if (n_extra > 0) {
      if (!columns) ui::draw_footer(p, {0, 168, 320, 36});
      for (int i = 0; i < n_moves; ++i) {
        ui::Style st;
        st.primary = true;
        mon::MoveInfo info;
        data_->move(data_->move_by_hash(moves[i]), &info);
        if (ui.button(static_cast<ui::Id>(kMove0 + i), move_rect(i, n_extra), info.name, st)) return use_move(moves[i]);
      }
      if (can_change && ui.button(kChangeId, change_rect(n_moves, n_extra), n_extra > 3 || columns ? "Moves" : "Change moves")) {
        sheet_ = false;
        relearning_ = relearn_.open(data_, &party_->mons[cursor_], sprites_);
        return relearning_ ? ui::Result::Push : ui::Result::Stay;
      }
      if (can_hat && ui.button(kHatId, hat_rect(n_extra, can_change), "Hat")) {
        sheet_ = false;
        hatting_ = true;
        hats_->open(data_, sprites_, &party_->mons[cursor_]);
        return ui::Result::Push;
      }
    }
    if (ui.button(kSummaryId, rect_of(x0, 208, bw, 28), "Summary", ui::Style{true, egg, nullptr})) {
      sheet_ = false;
      if (summary_) {
        summary_->open(data_, party_, sprites_, cursor_, trainer_, trainer_id_);
        return ui::Result::Push;
      }
    }
    ui::Style sw;
    sw.disabled = party_->count < 2;
    if (ui.button(kSwitchId, rect_of(x0 + step, 208, bw, 28), "Switch", sw)) {
      sheet_ = false;
      moving_ = cursor_;
      ui.focus(static_cast<ui::Id>(kCard0 + cursor_));
    }
    ui::Style nick;
    nick.disabled = egg;
    if (ui.button(kNicknameId, rect_of(x0 + 2 * step, 208, bw, 28), "Nickname", nick)) {
      const mon::Pokemon& m = party_->mons[cursor_];
      mon::Species sp;
      if (mon::compose(*data_, m.body, m.head, &sp)) {
        sheet_ = false;
        naming_ = cursor_;
        keyboard_.open_nickname(sp.name, m.nickname);
        return ui::Result::Push;
      }
    }
    ui::Style back;
    back.glyph = "B";
    if (ui.button(kCancelId, rect_of(x0 + (holds ? 4 : 3) * step, 208, bw, 28), "Cancel", back) || ui.act(Act::Cancel)) {
      ui.consume();
      sheet_ = false;
      ui.focus(static_cast<ui::Id>(kCard0 + cursor_));
    }
    return ui::Result::Stay;
  }
  ui::Style back;
  back.glyph = "B";
  if (ui.button(kBackId, rect_of(8, 208, 96, 28), moving_ >= 0 ? "Cancel" : "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    if (moving_ >= 0) {
      moving_ = -1;
      return ui::Result::Stay;
    }
    chosen_ = -1;
    return ui::Result::Pop;
  }
  return ui::Result::Stay;
}

void PartyScreen::draw_top(ui::Painter& p) {
  if (!party_ || party_->count == 0 || !data_) return;
  const ui::Theme& th = ui::theme();
  const int i = cursor_ < party_->count ? cursor_ : 0;
  const mon::Pokemon& m = party_->mons[i];
  mon::Species sp;
  mon::compose(*data_, m.body, m.head, &sp);
  ui::draw_top_sheet(p, 0x101420E0);
  if (th.pixel) ui::draw_picture_frame(p, {4, 12, 200, 200});
  ui::draw_info_frame(p, {206, 12, 190, 200});  // sprite card (mock a4/a8)
  const int handle = mon_picture(sprites_, m);
  if (handle >= 0) p.battler(handle, 8, 16, 2.0f, false, 0.75f);
  draw_sprite_credit(p, sprites_, mon::art_body(m), mon::art_head(m), mon::art_pick(m), 104, th.pixel ? 218 : 212, Align::Center, 0.8f);
  const float x = ui::info_text_x();
  char buf[64];
  p.text(x, 24, mon::display_name(m, sp), 0.75f, th.text, Align::Left, 0.8f);
  if (m.egg()) {
    draw_egg_state(p, m, x, 60);
    return;
  }
  std::snprintf(buf, sizeof buf, "Lv. %u", m.level);
  p.text(x, 54, buf, 0.55f, th.text, Align::Left, 0.8f);
  draw_shiny_stars(p, m.shiny, x + 72, 58, 0.8f);
  const int total = m.stats[mon::kHp];
  p.rect(x, 84, 168, 8, 0x303030FF, 0.8f);
  p.rect(x, 84, 168.0f * (total > 0 ? static_cast<float>(m.hp) / total : 0.0f), 8, hp_bar_colour(m.hp, total), 0.81f);
  std::snprintf(buf, sizeof buf, "HP %d / %d", m.hp, total);
  p.text(x, 96, buf, 0.5f, th.text, Align::Left, 0.8f);
  if (const char* tag = m.hp == 0 ? "Fainted" : status_tag(m.status)) p.text(x, 120, tag, 0.5f, th.danger, Align::Left, 0.8f);
  if (m.item) {
    std::snprintf(buf, sizeof buf, "Holding: %s", data_->item_name(m.item));
    p.text(x, 176, buf, 0.45f, th.text, Align::Left, 0.8f);
  }
  p.text(x, 150, data_->type_name(sp.type1), 0.5f, ui::type_colour(data_->type_hash(sp.type1)), Align::Left, 0.8f);
  if (sp.type2 != sp.type1)
    p.text(x + 80, 150, data_->type_name(sp.type2), 0.5f, ui::type_colour(data_->type_hash(sp.type2)), Align::Left, 0.8f);
}

}  // namespace pif::screens
