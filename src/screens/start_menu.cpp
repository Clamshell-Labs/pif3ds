#include "screens/start_menu.h"

#include <cstdio>

#include "screens/trainer_card.h"
#include "ui/theme.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

void StartMenuScreen::open(const StartMenuInfo& info) {
  info_ = info;
  action_ = Action::None;
  confirm_ = false;
}

void StartMenuScreen::enter(ui::Ui& ui) { ui.focus(info_.party > 0 ? kPartyId : kBagId); }

void StartMenuScreen::since_text(int32_t s, char* out, int cap) {
  if (s < 0) std::snprintf(out, cap, "Not saved yet");
  else if (s < 60) std::snprintf(out, cap, "%d s ago", static_cast<int>(s));
  else if (s < 3600) std::snprintf(out, cap, "%d min %d s ago", static_cast<int>(s / 60), static_cast<int>(s % 60));
  else std::snprintf(out, cap, "%d h %d min ago", static_cast<int>(s / 3600), static_cast<int>(s / 60 % 60));
}

ui::Result StartMenuScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  ui::draw_ground(p, {0, 0, 320, 240});
  if (confirm_) {
    char since[48], line[80];
    since_text(info_.since_save, since, sizeof since);
    ui::plain_ground_text(p, 160, 24, "Save before quitting?", 0.6f, th.text, Align::Center);
    std::snprintf(line, sizeof line, "Last saved: %s", since);
    ui::plain_ground_text(p, 160, 50, line, 0.45f, info_.since_save < 0 || info_.since_save >= 60 ? th.accent : th.dim, Align::Center);
    ui::Style save;
    save.primary = true;
    if (ui.button(kSaveQuitId, rect_of(8, 80, 304, 44), "Save and quit", save)) {
      action_ = Action::SaveAndQuit;
      return ui::Result::Pop;
    }
    if (ui.button(kQuitNowId, rect_of(8, 132, 304, 44), "Quit without saving")) {
      action_ = Action::Quit;
      return ui::Result::Pop;
    }
    ui::Style back;
    back.glyph = "B";
    if (ui.button(kBackId, rect_of(8, 190, 304, 40), "Back", back) || ui.act(Act::Cancel)) {
      ui.consume();
      confirm_ = false;
      ui.focus(kQuitId);
    }
    return ui::Result::Stay;
  }
  const bool plain = th.look == ui::Look::FusionLab;
  ui::Style ghost;
  ghost.ghost = true;
  if (th.look == ui::Look::KantoClassic) ui::draw_card(p, {8, 8, 305, 173}, false, 0, 0.2f);
  // The player: money, badges and play time; opens the card's background.
  if (ui.button(kCardId, card_rect(), "", ghost)) {
    action_ = Action::Card;
    return ui::Result::Pop;
  }
  draw_card(p, ui.focused() == kCardId);
  using ui::px::Icon;
  const Tile tiles[kTiles] = {
      {kDexId, "Pok\xC3\xA9""dex", Action::Dex, !info_.pokedex, 0xE87830FFu, Icon::Dex, {"Look up the Pok\xC3\xA9mon", "you have seen and caught."}},
      {kPartyId, "Pok\xC3\xA9mon", Action::Party, info_.party == 0, 0x38B858FFu, Icon::Ball,
       {"Check and organize Pok\xC3\xA9mon", "that are traveling with you."}},
      {kBagId, "Bag", Action::Bag, false, 0xF0B030FFu, Icon::Bag, {"Use, sort or toss", "the items you carry."}},
      {kMapId, "Map", Action::Map, !info_.town_map, 0x30A0A8FFu, Icon::Map, {"See where you are", "in the region."}},
      {kQuestsId, "Quests", Action::Quests, !info_.quests, 0xD06890FFu, Icon::Quests, {"Read what people have", "asked you to do."}},
      {kSaveId, "Save", Action::Save, false, 0x4888D8FFu, Icon::Save, {"Save your progress", "so you can go on later."}},
      {kOptionsId, "Options", Action::Options, false, 0x687880FFu, Icon::Gear, {"Change how the game", "looks, sounds and plays."}},
      {kQuitId, "Quit game", Action::None, false, 0xE04848FFu, Icon::Quit, {"Go back to the", "title screen."}},
      {kCloseId, "Close", Action::None, false, 0x9060C0FFu, Icon::Close, {"Close this menu", "and go on playing."}}};
  static constexpr const char* kCardHelp[2] = {"Choose the background", "of your Trainer Card."};
  if (th.look == ui::Look::KantoClassic) {
    const Tile* at = nullptr;
    for (const Tile& t : tiles)
      if (ui.focused() == t.id) at = &t;
    draw_help(p, at ? at->help : kCardHelp);
  }
  for (int i = 0; i < kTiles; ++i) {
    ui::Style st;
    st.disabled = tiles[i].disabled;
    st.colour = tiles[i].colour;
    st.ghost = !plain;
    if (tiles[i].id == kCloseId) st.glyph = "B";
    const bool hit = ui.button(tiles[i].id, tile_rect(i), tiles[i].label, st);
    if (!plain) draw_tile(p, tiles[i], tile_rect(i), ui.focused() == tiles[i].id);
    if (!hit) continue;
    if (tiles[i].id == kQuitId) {
      confirm_ = true;
      ui.focus(kSaveQuitId);
      return ui::Result::Stay;
    }
    if (tiles[i].id == kCloseId) return ui::Result::Pop;
    action_ = tiles[i].act;
    return ui::Result::Pop;
  }
  if (ui.act(Act::Cancel) || ui.act(Act::Start)) {
    ui.consume();
    return ui::Result::Pop;
  }
  return ui::Result::Stay;
}

void StartMenuScreen::draw_card(ui::Painter& p, bool selected) const {
  const ui::Theme& th = ui::theme();
  const ui::Rect r = card_rect();
  char money[24], badges[24], played[16];
  std::snprintf(money, sizeof money, "$%d", info_.money);
  std::snprintf(badges, sizeof badges, "Badges %d", info_.badges);
  std::snprintf(played, sizeof played, "%u:%02u", static_cast<unsigned>(info_.play_seconds / 3600),
                static_cast<unsigned>(info_.play_seconds / 60 % 60));
  switch (th.look) {
    case ui::Look::JohtoTouch:
      ui::draw_red_end_card(p, r, selected);
      p.text_ds(40, 27, played, 0.5f, 0xFFFFFFFFu, 0x801818FFu, Align::Center);
      p.text_ds(80, 15, info_.player_name, 0.5f, th.text, 0xC8C8C0FFu);
      p.text(80, 34, money, 0.4f, th.dim);
      p.text(150, 34, badges, 0.4f, th.dim);
      p.text(276, 17, info_.map_name, 0.4f, th.dim, Align::Right);
      ui::draw_icon(p, ui::px::Icon::Card, 286, 25);
      return;
    case ui::Look::KantoClassic:
      if (selected) {
        p.rect(r.x, r.y, r.w, r.h, 0xF8E8D8FFu, 0.35f);
        ui::draw_cursor(p, r.x + 5, r.y + 11, 0.45f);
      }
      ui::draw_icon(p, ui::px::Icon::Card, r.x + 15, r.y + 8);
      p.text_ds(r.x + 38, r.y + 3, info_.player_name, 0.5f, th.text, th.shadow);
      p.text(r.x + 38, r.y + 18, money, 0.4f, th.text);
      p.text(r.x + r.w - 5, r.y + 18, played, 0.4f, 0x7088A0FFu, Align::Right);
      return;
    case ui::Look::UnovaSleek:
      ui::draw_footer(p, {0, 0, 320, 45});
      p.rect(0, 44, 320, selected ? 2 : 1, 0xF8F8F8FFu, 0.31f);
      if (selected) p.outline(2, 2, 316, 40, 2, 0xF8F8F8FFu, 0.31f);
      ui::draw_icon(p, ui::px::Icon::Card, 14, 14);
      p.text(44, 7, info_.player_name, 0.5f, th.text);
      p.text(44, 25, money, 0.4f, th.dim);
      p.text(114, 25, badges, 0.4f, th.dim);
      p.text(308, 7, played, 0.5f, th.text, Align::Right);
      p.text(308, 25, info_.map_name, 0.4f, th.dim, Align::Right);
      return;
    default: break;
  }
  if (!th.pixel) return p.text(160, 6, "Menu", 0.55f, th.accent, Align::Center);
  ui::draw_card(p, r, selected);
  p.text_ds(302, 31, "Card background", 0.45f, th.accent, th.shadow, Align::Right);
  p.text_ds(18, 16, info_.player_name, 0.6f, th.text, th.shadow);
  p.text_ds(18, 32, money, 0.45f, th.dim, th.shadow);
  p.text_ds(18, 46, badges, 0.45f, th.dim, th.shadow);
  p.text_ds(302, 16, played, 0.45f, th.text, th.shadow, Align::Right);
  p.text_ds(302, 46, info_.map_name, 0.45f, th.dim, th.shadow, Align::Right);
}

void StartMenuScreen::draw_tile(ui::Painter& p, const Tile& t, ui::Rect r, bool selected) const {
  const ui::Theme& th = ui::theme();
  const uint32_t colour = t.disabled ? ui::kDisabled : t.colour;
  switch (th.look) {
    case ui::Look::JohtoTouch: {
      const int cx = r.x + 31, cy = r.y + 28;
      ui::draw_orb(p, cx, cy, colour, selected);
      ui::draw_icon(p, t.icon, cx - 8, cy - 9);
      ui::draw_slot(p, rect_of(cx - 30, cy + 31, 61, 15), 6, 0x101828FFu, 0x101828FFu, 0.3f);
      p.text(cx + 0.5f, cy + 32, t.label, 0.4f, t.disabled ? 0x788898FFu : 0xF8F8F8FFu, Align::Center, 0.4f);
      return;
    }
    case ui::Look::KantoClassic:
      if (selected) {
        p.rect(r.x, r.y, r.w, r.h, 0xF8E8D8FFu, 0.35f);
        ui::draw_cursor(p, r.x + 5, r.y + 11, 0.45f);
      }
      ui::draw_icon(p, t.icon, r.x + 15, r.y + 8);
      p.text_ds(r.x + 38, r.y + 10, t.label, 0.5f, t.disabled ? 0xA0A8B0FFu : th.text, th.shadow);
      return;
    default:
      ui::draw_card(p, r, selected);
      p.rect(r.x + 2, r.y + 12, 4, r.h - 15, colour, 0.31f);
      ui::draw_icon(p, t.icon, r.x + 12, r.y + 18);
      p.text(r.x + 35, r.y + 20, t.label, 0.5f, t.disabled ? 0x686C78FFu : th.text);
      return;
  }
}

void StartMenuScreen::draw_help(ui::Painter& p, const char* const (&help)[2]) {
  ui::draw_card(p, {8, 184, 305, 51}, false, 0x285068FFu);
  for (int i = 0; i < 2; ++i) p.text_ds(18, 192 + 16.0f * i, help[i], 0.5f, 0xF8F8F8FFu, 0x102838FFu);
}

void StartMenuScreen::draw_top(ui::Painter& p) {
  const ui::Theme& th = ui::theme();
  if (info_.state) {
    char since[48];
    since_text(info_.since_save, since, sizeof since);
    p.rect(0, 0, 400, 240, 0x100818FFu, 0.7f);
    if (draw_trainer_card(p, *info_.state, info_.state->card, since)) {
      p.text(200, 5, info_.map_name, 0.45f, 0xFFFFFFFFu, Align::Center, 0.73f);
      return;
    }
  }
  // Without the game's pictures: a panel in the current style over the dimmed map.
  ui::draw_top_sheet(p, 0x00000080);
  ui::draw_panel(p, {60, 30, 280, 180}, false, 0.71f);
  if (!th.pixel) p.outline(60, 30, 280, 180, 2, th.border > 0 ? th.edge : th.accent, 0.72f);
  p.text(76, 42, info_.player_name, 0.7f, th.text, Align::Left, 0.73f);
  p.text(324, 48, info_.map_name, 0.45f, th.dim, Align::Right, 0.73f);
  char line[64];
  struct Row {
    const char* label;
    char value[40];
  } rows[4];
  rows[0].label = "Money";
  std::snprintf(rows[0].value, sizeof rows[0].value, "$%d", info_.money);
  rows[1].label = "Badges";
  std::snprintf(rows[1].value, sizeof rows[1].value, "%d", info_.badges);
  rows[2].label = "Play time";
  std::snprintf(rows[2].value, sizeof rows[2].value, "%u:%02u", static_cast<unsigned>(info_.play_seconds / 3600),
                static_cast<unsigned>(info_.play_seconds / 60 % 60));
  rows[3].label = "Last saved";
  since_text(info_.since_save, rows[3].value, sizeof rows[3].value);
  for (int i = 0; i < 4; ++i) {
    const float y = 82 + i * 28.0f;
    p.text(76, y, rows[i].label, 0.5f, th.dim, Align::Left, 0.73f);
    p.text(324, y, rows[i].value, 0.5f, th.text, Align::Right, 0.73f);
  }
  std::snprintf(line, sizeof line, "UI style: %s", ui::theme_style_name(ui::theme_style()));
  p.text(200, 214, line, 0.4f, th.pixel ? th.dim : 0xFFFFFFC0, Align::Center, 0.73f);
}

}  // namespace pif::screens
