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
    p.text(160, 24, "Save before quitting?", 0.6f, th.text, Align::Center);
    std::snprintf(line, sizeof line, "Last saved: %s", since);
    p.text(160, 50, line, 0.45f, info_.since_save < 0 || info_.since_save >= 60 ? th.accent : th.dim, Align::Center);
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
  if (th.pixel) {
    // Trainer card (money and play time on the name row).
    if (ui.act(Act::Up) && (ui.focused() == kDexId || ui.focused() == kPartyId || ui.focused() == kBagId)) {
      ui.consume();
      ui.focus(kCardId);
    }
    ui::Style ghost;
    ghost.ghost = true;
    if (ui.button(kCardId, {8, 8, 304, 56}, "", ghost)) {
      action_ = Action::Card;
      return ui::Result::Pop;
    }
    ui::draw_card(p, {8, 8, 304, 56}, ui.focused() == kCardId);
    p.text_ds(302, 31, "Card background", 0.45f, th.accent, 0xD0D0C8FFu, Align::Right);
    p.text_ds(18, 16, info_.player_name, 0.6f, th.text, 0xD0D0C8FFu);
    char line[48];
    std::snprintf(line, sizeof line, "$%d", info_.money);
    p.text_ds(18, 32, line, 0.45f, th.dim, 0xD0D0C8FFu);
    std::snprintf(line, sizeof line, "Badges %d", info_.badges);
    p.text_ds(18, 46, line, 0.45f, th.dim, 0xD0D0C8FFu);
    std::snprintf(line, sizeof line, "%u:%02u", static_cast<unsigned>(info_.play_seconds / 3600),
                  static_cast<unsigned>(info_.play_seconds / 60 % 60));
    p.text_ds(302, 16, line, 0.45f, th.text, 0xD0D0C8FFu, Align::Right);
    p.text_ds(302, 46, info_.map_name, 0.45f, th.dim, 0xD0D0C8FFu, Align::Right);
  } else {
    p.text(160, 6, "Menu", 0.55f, th.accent, Align::Center);
  }
  struct Tile {
    ui::Id id;
    const char* label;
    Action act;
    bool disabled;
    uint32_t colour;
  };
  const Tile tiles[kTiles] = {{kDexId, "Pok\xC3\xA9""dex", Action::Dex, !info_.pokedex, 0xE87830FFu},
                               {kPartyId, "Pok\xC3\xA9mon", Action::Party, info_.party == 0, 0x38B858FFu},
                               {kBagId, "Bag", Action::Bag, false, 0xF0B030FFu},
                               {kMapId, "Map", Action::Map, !info_.town_map, 0x30A0A8FFu},
                               {kSaveId, "Save", Action::Save, false, 0x4888D8FFu},
                               {kOptionsId, "Options", Action::Options, false, 0x687880FFu},
                               {kQuitId, "Quit game", Action::None, false, 0xE04848FFu},
                               {kCloseId, "Close", Action::None, false, 0x9060C0FFu}};
  for (int i = 0; i < kTiles; ++i) {
    ui::Style st;
    st.disabled = tiles[i].disabled;
    st.colour = tiles[i].colour;
    if (tiles[i].id == kCloseId) st.glyph = "B";
    if (!ui.button(tiles[i].id, tile_rect(i), tiles[i].label, st)) continue;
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
