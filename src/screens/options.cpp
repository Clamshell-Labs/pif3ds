#include "screens/options.h"

#include <cstdio>

#include "ui/theme.h"
#include "ui/wrap.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

namespace {
const char* const kLabels[OptionsScreen::kRows] = {"UI style", "Text speed", "Music volume", "Sound volume",
                                                       "Default movement", "Battle effects", "Debug tools"};
// Descriptions as IF words them where it has the option.
const char* const kHelp[OptionsScreen::kRows] = {
    "The look of the menus. More styles are coming.",
    "Sets the speed at which the text is displayed.",
    "Volume of the background music and jingles.",
    "Volume of sound effects and Pok\xC3\xA9mon cries.",
    "Default to walking or running when not holding the Run key (B).",
    "Display move animations in battles.",
    "Frame times and map numbers on the top screen, and the testing shortcuts: L/R jump between maps, SELECT shows blocked tiles, SELECT+Y adds a Pok\xC3\xA9mon, SELECT+X switches boy/girl.",
};
const char* const kTextSpeeds[world::Options::kTextSpeeds] = {"Normal", "Fast", "Instant"};
}  // namespace

void OptionsScreen::open(world::Options* options) {
  o_ = options;
  focus_ = 0;
  changed_ = false;
}

void OptionsScreen::enter(ui::Ui& ui) { ui.focus(kRow0); }

const char* OptionsScreen::value(int row) const {
  switch (row) {
    case 0: return ui::theme_style_name(o_->ui_style);
    case 1: return kTextSpeeds[o_->text_speed % world::Options::kTextSpeeds];
    case 2: case 3: {
      static char buf[2][8];
      const int v = row == 2 ? o_->music_volume : o_->se_volume;
      if (v == 0) return "Off";
      std::snprintf(buf[row - 2], sizeof buf[0], "%d%%", v * 10);
      return buf[row - 2];
    }
    case 4: return o_->run_style ? "Running" : "Walking";
    case 5: return o_->battle_effects ? "On" : "Off";
    case 6: return o_->show_perf ? "On" : "Off";
    default: return "";
  }
}

void OptionsScreen::step(int row, int d) {
  auto wrap = [](int v, int n) { return static_cast<uint8_t>(((v % n) + n) % n); };
  switch (row) {
    case 0:
      o_->ui_style = wrap(o_->ui_style + d, ui::kThemeStyles);
      ui::set_theme_style(o_->ui_style);
      break;
    case 1: o_->text_speed = wrap(o_->text_speed + d, world::Options::kTextSpeeds); break;
    case 2: o_->music_volume = wrap(o_->music_volume + d, world::Options::kMaxVolume + 1); break;
    case 3: o_->se_volume = wrap(o_->se_volume + d, world::Options::kMaxVolume + 1); break;
    case 4: o_->run_style ^= 1; break;
    case 5: o_->battle_effects ^= 1; break;
    case 6: o_->show_perf ^= 1; break;
    default: return;
  }
  changed_ = true;
}

ui::Result OptionsScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  if (!o_) return ui::Result::Pop;
  ui::draw_ground(p, {0, 0, 320, 240});
  ui::ground_text(p, 160, 6, "Options", 0.55f, th.accent, Align::Center);
  // Left/Right change the focused row instead of moving focus.
  const ui::Id f = ui.focused();
  if (f >= kRow0 && f < kRow0 + kRows && (ui.act(Act::Left) || ui.act(Act::Right))) {
    step(f - kRow0, ui.act(Act::Left) ? -1 : 1);
    ui.consume();
  }
  const ui::Touch& t = ui.input().touch;
  for (int i = 0; i < kRows; ++i) {
    const ui::Rect r = row_rect(i);
    const ui::Id id = static_cast<ui::Id>(kRow0 + i);
    const bool hit = ui.button(id, r, "");
    if (ui.focused() == id) focus_ = i;
    p.text(r.x + 10, r.y + 4, kLabels[i], 0.48f, th.text, Align::Left, 0.56f);
    p.text(r.x + 190, r.y + 4, "<", 0.5f, th.dim, Align::Center, 0.56f);
    p.text(r.x + 246, r.y + 4, value(i), 0.45f, th.accent, Align::Center, 0.56f);
    p.text(r.x + 296, r.y + 4, ">", 0.5f, th.dim, Align::Center, 0.56f);
    if (hit) {
      // A tap on the left arrow steps back; anywhere else (or A) forward.
      const bool back = t.released && t.x < r.x + 206 && t.x >= r.x + 170;
      step(i, back ? -1 : 1);
    }
  }
  ui::Style done;
  done.glyph = "B";
  done.primary = true;
  if (updates_) {
    if (ui.button(kUpdatesId, rect_of(164, 198, 148, 36), "Check for updates")) updates_->check_updates();
    if (ui.focused() == kUpdatesId) focus_ = kRows;
  }
  const ui::Rect done_r = updates_ ? rect_of(8, 198, 148, 36) : rect_of(8, 198, 304, 36);
  if (ui.button(kDoneId, done_r, "Done", done) || ui.act(Act::Cancel) || ui.act(Act::Start)) {
    ui.consume();
    return ui::Result::Pop;
  }
  return ui::Result::Stay;
}

void OptionsScreen::draw_top(ui::Painter& p) {
  const ui::Theme& th = ui::theme();
  ui::draw_top_sheet(p, 0x00000090);
  ui::draw_panel(p, {40, 60, 320, 120}, false, 0.71f);
  if (!th.pixel) p.outline(40, 60, 320, 120, 2, th.border > 0 ? th.edge : th.accent, 0.72f);
  if (focus_ >= kRows) {  // the updates button
    p.text(56, 72, "Updates", 0.6f, th.accent, Align::Left, 0.73f);
    char lines[3][80];
    const int n = ui::wrap_text(p, updates_ ? updates_->update_status() : "", 0.45f, 288, &lines[0][0], 80, 3);
    for (int i = 0; i < n; ++i) p.text(56, 100 + i * 16.0f, lines[i], 0.45f, th.text, Align::Left, 0.73f);
    return;
  }
  p.text(56, 72, kLabels[focus_], 0.6f, th.accent, Align::Left, 0.73f);
  char lines[3][80];
  const int n = ui::wrap_text(p, kHelp[focus_], 0.45f, 288, &lines[0][0], 80, 3);
  for (int i = 0; i < n; ++i) p.text(56, 100 + i * 16.0f, lines[i], 0.45f, th.text, Align::Left, 0.73f);
  char line[64];
  std::snprintf(line, sizeof line, "%s", value(focus_));
  p.text(344, 150, line, 0.55f, th.text, Align::Right, 0.73f);
}

}  // namespace pif::screens
