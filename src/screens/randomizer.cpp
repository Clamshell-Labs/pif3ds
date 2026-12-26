#include "screens/randomizer.h"

#include <cstdio>

#include "ui/theme.h"
#include "ui/wrap.h"
#include "world/randomizer.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

namespace {
enum Setting {
  kWild, kKind, kRange, kFuse, kCustoms, kLegendary,                             // wild Pokémon
  kStarters, kStatic, kGift,                                                     // the ones events give
  kTrainers, kTeamRange, kTeamCustoms, kOneType, kGymTypes, kGymCustoms, kEach,  // trainers
  kFound, kGiven, kFoundTms, kGivenTms, kShops, kHeld, kSettings
};
constexpr int kFirst[RandomizerScreen::kPages + 1] = {kWild, kStarters, kTrainers, kFound, kSettings};
const char* const kPageNames[RandomizerScreen::kPages] = {"Wild", "Special", "Trainers", "Items"};

// One switch each, as IF words them where it has the option; 0 = more than a
// switch.
const struct {
  const char* label;
  int sw;
  const char* help;
} kRows[kSettings] = {
    {"Pok\xC3\xA9mon", world::kSwWild, "Wild Pok\xC3\xA9mon are other ones than usual."},
    {"Type", 0, nullptr},
    {"Randomness degree", 0, nullptr},
    {"Fuse everything", world::kSwFuseEverything, "All wild Pok\xC3\xA9mon will already be pre-fused."},
    {"Custom sprites only", world::kSwWildCustoms, "Include only fusions that have a custom sprite. For 'Fuse everything'."},
    {"Allow legendaries", world::kSwLegendaries,
     "Regular Pok\xC3\xA9mon can also be randomized into legendaries. When off, only legendaries can turn into others."},
    {"Starters", 0, nullptr},
    {"Static encounters", world::kSwStatics, "Randomize Pok\xC3\xA9mon that appear in the overworld (including legendaries)."},
    {"Gift Pok\xC3\xA9mon", world::kSwGifts, "Randomize Pok\xC3\xA9mon that are gifted to the player."},
    {"Trainers", world::kSwTrainers, "Trainers have other Pok\xC3\xA9mon than usual."},
    {"Randomness degree", 0, nullptr},
    {"Custom sprites only", world::kSwTrainersCustoms, "Use only fusions that have a custom sprite in trainer teams."},
    {"Single-type gyms", world::kSwGymsSeparately, "Limit gym trainers to the type of their gym."},
    {"Shuffle gym types", world::kSwGymTypes, "Each gym has another type than usual."},
    {"Gyms: customs only", world::kSwGymCustoms, "Use only fusions that have a custom sprite in gyms."},
    {"Gyms: new each time", world::kSwGymEachBattle,
     "The Pok\xC3\xA9mon of gym trainers change each time you try a battle again."},
    {"Found items", world::kSwFoundItems, "Randomize the items you find on the ground."},
    {"Given items", world::kSwGivenItems, "Randomize the items people give you. Key items stay as they are."},
    {"Found TMs", world::kSwFoundTms, "Randomize the TMs you find on the ground."},
    {"Given TMs", world::kSwGivenTms, "Randomize the TMs people give you, gym leaders too."},
    {"Shop items", world::kSwShopItems, "Randomize what shops sell. Pok\xC3\xA9 Balls stay available."},
    {"Trainer held items", world::kSwHeldItems, "Trainers' Pok\xC3\xA9mon hold random items."},
};
// "Randomness degree": how far apart the stat totals may be. IF's presets
// before the intro are Balanced, Moderate and Insane.
constexpr int kRanges[] = {25, 50, 100, 200, 300, 500};
constexpr int kRangeCount = static_cast<int>(sizeof kRanges / sizeof kRanges[0]);

int range_var(int s) { return s == kRange ? world::kVarWildRange : world::kVarTrainerRange; }
}  // namespace

void RandomizerScreen::open(world::GameState* gs, bool new_game) {
  gs_ = gs;
  new_game_ = new_game;
  cancelled_ = false;
  page_ = focus_ = 0;
}

void RandomizerScreen::enter(ui::Ui& ui) { ui.focus(kRow0); }

int RandomizerScreen::rows() const { return kFirst[page_ + 1] - kFirst[page_]; }

bool RandomizerScreen::idle(int s) const {
  if (s > kWild && s <= kLegendary) {
    if (s == kCustoms && !gs_->switch_on(world::kSwFuseEverything)) return true;
    return !gs_->switch_on(world::kSwWild);
  }
  if (s == kStatic || s == kGift) return !gs_->switch_on(world::kSwWild);
  if (s == kGymCustoms || s == kEach || s == kGymTypes)
    if (!gs_->switch_on(world::kSwGymsSeparately)) return true;
  return s > kTrainers && s <= kEach && !gs_->switch_on(world::kSwTrainers);
}

const char* RandomizerScreen::value(int s) const {
  static char buf[12];
  switch (s) {
    case kKind: return gs_->switch_on(world::kSwWildArea) ? "Area" : "Global";
    case kRange: case kTeamRange:
      std::snprintf(buf, sizeof buf, "%d", static_cast<int>(gs_->variable(range_var(s))));
      return buf;
    case kStarters:
      if (!gs_->switch_on(world::kSwStarters)) return "Off";
      return gs_->switch_on(world::kSwStartersFirstStage) ? "1st Stage" : "Any";
    default: return gs_->switch_on(kRows[s].sw) ? "On" : "Off";
  }
}

void RandomizerScreen::step(int s, int d) {
  using namespace world;
  auto flip = [&](int sw) { gs_->set_switch(sw, !gs_->switch_on(sw)); };
  switch (s) {
    case kKind:
      flip(kSwWildArea);
      gs_->set_switch(kSwWildGlobal, !gs_->switch_on(kSwWildArea));
      break;
    case kRange: case kTeamRange: {
      const int now = gs_->variable(range_var(s));
      int i = 0;
      while (i < kRangeCount - 1 && kRanges[i] < now) ++i;  // Help Man takes any number
      gs_->set_variable(range_var(s), kRanges[(i + d + kRangeCount) % kRangeCount]);
      break;
    }
    case kStarters: {  // off, first stage, any
      const int now = !gs_->switch_on(kSwStarters) ? 0 : gs_->switch_on(kSwStartersFirstStage) ? 1 : 2;
      const int next = (now + d + 3) % 3;
      gs_->set_switch(kSwStarters, next != 0);
      gs_->set_switch(kSwStartersFirstStage, next == 1);
      break;
    }
    default: flip(kRows[s].sw);
  }
  // The game's menus keep these in step.
  if (s == kWild) gs_->set_switch(kSwWildGlobal, gs_->switch_on(kSwWild) && !gs_->switch_on(kSwWildArea));
  if (s == kEach) gs_->set_switch(kSwGymPersist, !gs_->switch_on(kSwGymEachBattle));
  if (s >= kFound && s <= kShops) {
    const bool items = gs_->switch_on(kSwFoundItems) || gs_->switch_on(kSwGivenItems);
    const bool tms = gs_->switch_on(kSwFoundTms) || gs_->switch_on(kSwGivenTms);
    gs_->set_switch(kSwGoods, items);
    gs_->set_switch(kSwItemsMapped, items);
    gs_->set_switch(kSwTms, tms);
    gs_->set_switch(kSwItemsGeneral, items || tms || gs_->switch_on(kSwShopItems));
  }
  gs_->set_switch(kSwEverRandomized, true);
}

ui::Result RandomizerScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  if (!gs_) return ui::Result::Pop;
  ui::draw_ground(p, {0, 0, 320, 240});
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
  const ui::Id f = ui.focused();
  if (f >= kRow0 && f < kRow0 + rows() && (ui.act(Act::Left) || ui.act(Act::Right))) {
    step(kFirst[page_] + f - kRow0, ui.act(Act::Left) ? -1 : 1);
    ui.consume();
  }
  const ui::Touch& t = ui.input().touch;
  for (int i = 0; i < rows(); ++i) {
    const ui::Rect r = row_rect(i);
    const ui::Id id = static_cast<ui::Id>(kRow0 + i);
    const bool hit = ui.button(id, r, "");
    if (ui.focused() == id) focus_ = i;
    const int s = kFirst[page_] + i;
    p.text(r.x + 10, r.y + 4, kRows[s].label, 0.48f, idle(s) ? th.dim : th.text, Align::Left, 0.56f);
    p.text(r.x + 190, r.y + 4, "<", 0.5f, th.dim, Align::Center, 0.56f);
    p.text(r.x + 246, r.y + 4, value(s), 0.45f, idle(s) ? th.dim : th.accent, Align::Center, 0.56f);
    p.text(r.x + 296, r.y + 4, ">", 0.5f, th.dim, Align::Center, 0.56f);
    if (hit) step(s, t.released && t.x < r.x + 206 && t.x >= r.x + 170 ? -1 : 1);
  }
  ui::Style back, done;
  back.glyph = "B";
  done.primary = true;
  if (new_game_) {
    if (ui.button(kBackId, rect_of(8, 202, 100, 34), "Back", back) || ui.act(Act::Cancel)) {
      ui.consume();
      cancelled_ = true;
      return ui::Result::Pop;
    }
  } else {
    done.glyph = "B";
  }
  if (ui.button(kDoneId, new_game_ ? rect_of(116, 202, 196, 34) : rect_of(8, 202, 304, 34), new_game_ ? "Continue" : "Done",
                done) ||
      ui.act(Act::Start) || ui.act(Act::Cancel)) {
    ui.consume();
    return ui::Result::Pop;
  }
  return ui::Result::Stay;
}

void RandomizerScreen::draw_top(ui::Painter& p) {
  const ui::Theme& th = ui::theme();
  const int s = kFirst[page_] + (focus_ < rows() ? focus_ : 0);
  const char* help = kRows[s].help;
  if (s == kKind)
    help = gs_->switch_on(world::kSwWildArea) ? "Randomizes the encounters in each route individually."
                                              : "Randomizes Pok\xC3\xA9mon using a one-to-one mapping of the Pok\xC3\xA9" "dex.";
  if (s == kRange || s == kTeamRange)
    help = "The higher the number, the more random it is: how far the stats may be from the usual Pok\xC3\xA9mon's. "
           "25 is balanced, 50 moderate, 300 insane.";
  if (s == kStarters)
    help = !gs_->switch_on(world::kSwStarters)            ? "The starters aren't randomized."
           : gs_->switch_on(world::kSwStartersFirstStage) ? "The starters are always a first evolution Pok\xC3\xA9mon."
                                                          : "The starters can be any Pok\xC3\xA9mon.";
  ui::draw_top_sheet(p, new_game_ ? 0xC8DCE0FF : 0x00000090);
  ui::draw_panel(p, {40, 60, 320, 120}, false, 0.71f);
  if (!th.pixel) p.outline(40, 60, 320, 120, 2, th.border > 0 ? th.edge : th.accent, 0.72f);
  p.text(56, 72, kRows[s].label, 0.6f, th.accent, Align::Left, 0.73f);
  char lines[4][80];
  const int n = ui::wrap_text(p, help, 0.45f, 288, &lines[0][0], 80, 4);
  for (int i = 0; i < n; ++i) p.text(56, 100 + i * 16.0f, lines[i], 0.45f, th.text, Align::Left, 0.73f);
}

}  // namespace pif::screens
