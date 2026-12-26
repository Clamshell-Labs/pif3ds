#include "screens/options.h"

#include <cstdio>

#include "ui/theme.h"
#include "ui/wrap.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

namespace {
using world::GameState;
enum Setting {
  kUiStyle, kTextSpeed, kMusic, kSound, kMovement, kEffects, kDebug,                         // the console's
  kDifficulty, kLevelCaps, kBattleStyle, kNoReviving, kNoHealsBattle, kNoHealsField,         // the game's
  kAutosave, kAutosaveHealing, kAutosaveWin, kAutosaveSteps, kSettings
};
constexpr int kFirst[OptionsScreen::kPages + 1] = {kUiStyle, kDifficulty, kAutosave, kSettings};
const char* const kPageNames[OptionsScreen::kPages] = {"General", "Challenge", "Autosave"};
const char* const kLabels[kSettings] = {
    "UI style", "Text speed", "Music volume", "Sound volume", "Default movement", "Battle effects", "Debug tools",
    "Difficulty", "Level caps", "Battle style", "No reviving", "No heals (battles)", "No heals (overworld)",
    "Autosave", "When healing", "After trainer battles", "Every x steps"};
// Descriptions as IF words them where it has the option.
const char* const kHelp[kSettings] = {
    "The look of the menus. Left and Right show the others.",
    "Sets the speed at which the text is displayed.",
    "Volume of the background music and jingles.",
    "Volume of sound effects and Pok\xC3\xA9mon cries.",
    "Default to walking or running when not holding the Run key (B).",
    "Display move animations in battles.",
    "Frame times and map numbers on the top screen, and the testing shortcuts: L/R jump between maps, SELECT+B shows blocked tiles, SELECT+Y adds a Pok\xC3\xA9mon, SELECT+X switches boy/girl.",
    nullptr,  // difficulty_help
    "Prevents leveling above the next gym leader's highest leveled Pok\xC3\xA9mon.",
    nullptr,  // by its value
    "Fainted Pok\xC3\xA9mon cannot be revived.",
    "Healing items cannot be used during battles (excluding held berries).",
    "Healing items cannot be used in the overworld.",
    "Saves the game by itself, in the slot you are playing.",
    "Autosave when healing at a Pok\xC3\xA9mon Center.",
    "Autosave after each trainer battle.",
    "Autosave after a number of steps. The game may stop for a moment each time.",
};
const char* const kTextSpeeds[world::Options::kTextSpeeds] = {"Normal", "Fast", "Instant"};
constexpr int kStepChoices[] = {0, 100, 200, 500, 1000, 2000};
constexpr int kStepChoiceCount = static_cast<int>(sizeof kStepChoices / sizeof kStepChoices[0]);

int step_choice(const GameState& gs) {
  if (!gs.switch_on(GameState::kSwitchAutosaveSteps)) return 0;
  const int now = gs.variable(GameState::kVarAutosaveSteps);
  for (int i = 1; i < kStepChoiceCount; ++i)
    if (now <= kStepChoices[i]) return now > 0 ? i : 0;
  return kStepChoiceCount - 1;
}

const char* on_off(bool on) { return on ? "On" : "Off"; }
}  // namespace

const char* difficulty_help(int difficulty) {
  switch (difficulty) {
    case GameState::kEasy:
      return "All Pok\xC3\xA9mon in the team gain experience, and poison does no harm while you walk. "
             "Otherwise the same as Normal.";
    case GameState::kHard:
      return "Trainers' Pok\xC3\xA9mon are 10% higher in level, and trainers battle smarter. "
             "You aren't told which Pok\xC3\xA9mon comes out next.";
    default: return "The default experience. Levels are similar to the official games.";
  }
}

void OptionsScreen::open(world::Options* options, world::GameState* gs, const mon::MonData* data) {
  o_ = options;
  gs_ = gs;
  data_ = data;
  page_ = focus_ = 0;
  changed_ = false;
}

void OptionsScreen::enter(ui::Ui& ui) { ui.focus(kRow0); }

int OptionsScreen::rows() const { return kFirst[page_ + 1] - kFirst[page_]; }
int OptionsScreen::setting(int row) const { return kFirst[page_] + row; }

bool OptionsScreen::idle(int s) const { return s > kAutosave && gs_ && !gs_->autosave_on(); }

const char* OptionsScreen::value(int s) const {
  static char buf[8];
  switch (s) {
    case kUiStyle: return ui::theme_style_name(o_->ui_style);
    case kTextSpeed: return kTextSpeeds[o_->text_speed % world::Options::kTextSpeeds];
    case kMusic: case kSound: {
      const int v = s == kMusic ? o_->music_volume : o_->se_volume;
      if (v == 0) return "Off";
      std::snprintf(buf, sizeof buf, "%d%%", v * 10);
      return buf;
    }
    case kMovement: return o_->run_style ? "Running" : "Walking";
    case kEffects: return on_off(o_->battle_effects);
    case kDebug: return on_off(o_->show_perf);
    case kDifficulty: return GameState::difficulty_name(gs_->difficulty());
    case kLevelCaps: return on_off(gs_->challenge.level_caps);
    case kBattleStyle: return gs_->challenge.set_style ? "Set" : "Switch";
    case kNoReviving: return on_off(gs_->challenge.no_reviving);
    case kNoHealsBattle: return on_off(gs_->challenge.no_heals_battle);
    case kNoHealsField: return on_off(gs_->challenge.no_heals_field);
    case kAutosave: return on_off(gs_->autosave_on());
    case kAutosaveHealing: return on_off(gs_->variable(GameState::kVarAutosaveHealing) == 0);
    case kAutosaveWin: return on_off(gs_->switch_on(GameState::kSwitchAutosaveWin));
    case kAutosaveSteps: {
      const int i = step_choice(*gs_);
      if (i == 0) return "Off";
      std::snprintf(buf, sizeof buf, "%d", kStepChoices[i]);
      return buf;
    }
    default: return "";
  }
}

const char* OptionsScreen::help(int s) const {
  static char buf[160];
  if (s == kDifficulty) return difficulty_help(gs_->difficulty());
  if (s == kBattleStyle)
    return gs_->challenge.set_style ? "No prompt to switch Pok\xC3\xA9mon before the opponent sends the next one."
                                    : "Prompts to switch Pok\xC3\xA9mon before the opponent sends out the next one.";
  if (s == kLevelCaps) {
    const int cap = data_ ? data_->level_cap(gs_->badge_count(), gs_->difficulty() == GameState::kHard) : 0;
    if (cap > 0) {
      std::snprintf(buf, sizeof buf, "%s The cap is now Lv. %d.", kHelp[s], cap);
      return buf;
    }
  }
  return kHelp[s];
}

void OptionsScreen::step(int s, int d) {
  auto wrap = [](int v, int n) { return static_cast<uint8_t>(((v % n) + n) % n); };
  switch (s) {
    case kUiStyle:
      o_->ui_style = wrap(o_->ui_style + d, ui::kThemeStyles);
      ui::set_theme_style(o_->ui_style);
      break;
    case kTextSpeed: o_->text_speed = wrap(o_->text_speed + d, world::Options::kTextSpeeds); break;
    case kMusic: o_->music_volume = wrap(o_->music_volume + d, world::Options::kMaxVolume + 1); break;
    case kSound: o_->se_volume = wrap(o_->se_volume + d, world::Options::kMaxVolume + 1); break;
    case kMovement: o_->run_style ^= 1; break;
    case kEffects: o_->battle_effects ^= 1; break;
    case kDebug: o_->show_perf ^= 1; break;
    // The rest is part of the game's own save.
    case kDifficulty: gs_->set_difficulty(wrap(gs_->difficulty() + d, 3)); return;
    case kLevelCaps: gs_->challenge.level_caps ^= true; return;
    case kBattleStyle: gs_->challenge.set_style ^= true; return;
    case kNoReviving: gs_->challenge.no_reviving ^= true; return;
    case kNoHealsBattle: gs_->challenge.no_heals_battle ^= true; return;
    case kNoHealsField: gs_->challenge.no_heals_field ^= true; return;
    case kAutosave: gs_->set_switch(GameState::kSwitchAutosave, !gs_->autosave_on()); return;
    case kAutosaveHealing:
      gs_->set_variable(GameState::kVarAutosaveHealing, gs_->variable(GameState::kVarAutosaveHealing) == 0 ? 1 : 0);
      return;
    case kAutosaveWin:
      gs_->set_switch(GameState::kSwitchAutosaveWin, !gs_->switch_on(GameState::kSwitchAutosaveWin));
      return;
    case kAutosaveSteps: {
      const int i = wrap(step_choice(*gs_) + d, kStepChoiceCount);
      gs_->set_switch(GameState::kSwitchAutosaveSteps, i > 0);
      if (i > 0) gs_->set_variable(GameState::kVarAutosaveSteps, kStepChoices[i]);
      return;
    }
    default: return;
  }
  changed_ = true;
}

ui::Result OptionsScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  if (!o_) return ui::Result::Pop;
  ui::draw_ground(p, {0, 0, 320, 240});
  if (gs_) {
    int page = ui.tabs(kTabsId, rect_of(0, 0, 320, 26), kPageNames, kPages, page_);
    const bool shoulder = ui.act(Act::PrevPage) || ui.act(Act::NextPage);
    if (shoulder) {
      page = (page_ + (ui.act(Act::PrevPage) ? kPages - 1 : 1)) % kPages;
      ui.consume();
    }
    if (page != page_) {
      page_ = page;
      focus_ = 0;
      if (shoulder || ui.focused() != kTabsId) ui.focus(kRow0);
    }
  } else {
    ui::ground_text(p, 160, 6, "Options", 0.55f, th.accent, Align::Center);
  }
  const int rows = this->rows();
  // Left/Right change the focused row instead of moving focus.
  const ui::Id f = ui.focused();
  if (f >= kRow0 && f < kRow0 + rows && (ui.act(Act::Left) || ui.act(Act::Right))) {
    step(setting(f - kRow0), ui.act(Act::Left) ? -1 : 1);
    ui.consume();
  }
  const ui::Touch& t = ui.input().touch;
  for (int i = 0; i < rows; ++i) {
    const ui::Rect r = row_rect(i);
    const ui::Id id = static_cast<ui::Id>(kRow0 + i);
    const bool hit = ui.button(id, r, "");
    if (ui.focused() == id) focus_ = i;
    const int s = setting(i);
    p.text(r.x + 10, r.y + 4, kLabels[s], 0.48f, idle(s) ? th.dim : th.text, Align::Left, 0.56f);
    p.text(r.x + 190, r.y + 4, "<", 0.5f, th.dim, Align::Center, 0.56f);
    p.text(r.x + 246, r.y + 4, value(s), 0.45f, idle(s) ? th.dim : th.accent, Align::Center, 0.56f);
    p.text(r.x + 296, r.y + 4, ">", 0.5f, th.dim, Align::Center, 0.56f);
    if (hit) {
      // A tap on the left arrow steps back; anywhere else (or A) forward.
      const bool back = t.released && t.x < r.x + 206 && t.x >= r.x + 170;
      step(s, back ? -1 : 1);
    }
  }
  ui::Style done;
  done.glyph = "B";
  done.primary = true;
  const bool updates = updates_ && page_ == 0;
  if (updates) {
    if (ui.button(kUpdatesId, rect_of(164, 198, 148, 36), "Check for updates")) updates_->check_updates();
    if (ui.focused() == kUpdatesId) focus_ = kRows;
  }
  const ui::Rect done_r = updates ? rect_of(8, 198, 148, 36) : rect_of(8, 198, 304, 36);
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
  const int s = setting(focus_ < rows() ? focus_ : 0);
  p.text(56, 72, kLabels[s], 0.6f, th.accent, Align::Left, 0.73f);
  char lines[3][80];
  const int n = ui::wrap_text(p, help(s), 0.45f, 288, &lines[0][0], 80, 3);
  for (int i = 0; i < n; ++i) p.text(56, 100 + i * 16.0f, lines[i], 0.45f, th.text, Align::Left, 0.73f);
  char line[64];
  std::snprintf(line, sizeof line, "%s", value(s));
  p.text(344, 150, line, 0.55f, th.text, Align::Right, 0.73f);
}

}  // namespace pif::screens
