#include "screens/save_menu.h"

#include <cstdio>

namespace pif::screens {

using ui::Act;
using ui::Align;

SaveSummary SaveSummary::of(const world::GameState& gs, const char* location) {
  SaveSummary s;
  s.player = gs.player_name;
  s.location = location ? location : "";
  for (int b = 0; b < 16; ++b) s.badges += (gs.badges >> b) & 1;
  s.owned = gs.dex_owned_count();
  s.party = gs.party.count;
  s.seconds = gs.play_seconds;
  return s;
}

void draw_save_card(ui::Painter& p, const SaveSummary& s, ui::Rect r, bool framed) {
  const ui::Theme& th = ui::theme();
  if (framed || !th.pixel) ui::draw_panel(p, r);
  if (!th.pixel) p.outline(r.x, r.y, r.w, r.h, 1, th.edge, 0.55f);
  const float x = r.x + 12, v = r.x + r.w - 12;
  p.text(x, r.y + 8, s.location, 0.55f, th.pixel ? ui::theme().mark : th.accent, Align::Left, 0.56f);
  char buf[32];
  const struct {
    const char* label;
    int value;
  } rows[3] = {{"Player", -1}, {"Badges", s.badges}, {"Pok\xC3\xA9" "dex", s.owned}};
  float y = r.y + 34;
  for (const auto& row : rows) {
    p.text(x, y, row.label, 0.5f, th.dim, Align::Left, 0.56f);
    if (row.value < 0) {
      p.text(v, y, s.player, 0.5f, th.text, Align::Right, 0.56f);
    } else {
      std::snprintf(buf, sizeof buf, "%d", row.value);
      p.text(v, y, buf, 0.5f, th.text, Align::Right, 0.56f);
    }
    y += 22;
  }
  p.text(x, y, "Time", 0.5f, th.dim, Align::Left, 0.56f);
  std::snprintf(buf, sizeof buf, "%u:%02u", static_cast<unsigned>(s.seconds / 3600), static_cast<unsigned>(s.seconds / 60 % 60));
  p.text(v, y, buf, 0.5f, th.text, Align::Right, 0.56f);
}

void SaveScreen::open(const SaveSummary& s, SaveSink* sink, bool has_save) {
  sum_ = s;
  sink_ = sink;
  has_save_ = has_save;
  saved_ = close_after_msg_ = false;
  msg_.clear();
}

void SaveScreen::enter(ui::Ui& ui) { ui.focus(kSaveId); }

ui::Result SaveScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  ui::draw_ground(p, {0, 0, 320, 240});
  if (msg_.active()) {
    if (msg_.update(ui) && close_after_msg_) return ui::Result::Pop;
    return ui::Result::Stay;
  }
  ui::ground_text(p, 8, 5, "Save", 0.5f, th.accent);
  ui::ground_text(p, 312, 6, has_save_ ? "Overwrites your save" : "No save yet", 0.42f, th.dim, Align::Right);
  draw_save_card(p, sum_, rect_of(8, 28, 304, 140));
  ui::ground_text(p, 160, 176, "Would you like to save the game?", 0.45f, th.text, Align::Center);
  ui::draw_footer(p, {0, 204, 320, 36});
  ui::Style back;
  back.glyph = "B";
  if (ui.button(kCancelId, rect_of(8, 208, 96, 28), "Cancel", back) || ui.act(Act::Cancel)) {
    ui.consume();
    return ui::Result::Pop;
  }
  ui::Style save;
  save.primary = true;
  if (ui.button(kSaveId, rect_of(216, 208, 96, 28), "Save", save)) {
    saved_ = sink_ && sink_->save_game();
    char text[96];
    if (saved_) std::snprintf(text, sizeof text, "%s saved the game.", sum_.player);
    else std::snprintf(text, sizeof text, "Save failed. The SD card may be full or write-protected.");
    msg_.show(text);
    close_after_msg_ = true;
  }
  return ui::Result::Stay;
}

}  // namespace pif::screens
