#pragma once
#include <cstdint>

#include "mon/mon_data.h"
#include "mon/pokemon.h"
#include "screens/common.h"
#include "screens/hat.h"
#include "screens/keyboard.h"
#include "screens/relearn.h"
#include "screens/summary.h"
#include "screens/town_map.h"
#include "ui/screen.h"
#include "world/game_state.h"

// Party (docs/TOUCH_UI.md 5.5): 2x3 cards on the bottom, the focused
// Pokémon large on the top screen. Tapping a card (or A) opens its actions
// (Summary, Switch, Nickname, and above them Fly, Teleport, Dig and Flash
// for who knows them, and Change moves for who has forgotten some); Switch then waits for the card to swap with. In
// Choose mode (an item from the Bag, IF's team-full swap) a tap picks.
namespace pif::screens {

class PartyScreen : public ui::Screen {
 public:
  enum class Mode : uint8_t { Browse, Choose };
  enum : ui::Id { kCard0 = 1, kBackId = 10, kSummaryId, kSwitchId, kCancelId, kFlashId, kNicknameId, kTakeId, kHatId, kMove0, kChangeId = kMove0 + 4 };

  void open(const mon::MonData* data, mon::Party* party, ui::SpriteSource* sprites, SummaryScreen* summary,
            const char* trainer, uint32_t trainer_id, Mode mode = Mode::Browse, const char* prompt = nullptr);

  // Field moves used from here act on the game state: Flash at once, the rest
  // through GameState::field_move once the party has closed. Fly and Teleport
  // ask the town map where to.
  void set_state(world::GameState* gs, TownMapScreen* town_map = nullptr) { gs_ = gs, town_map_ = town_map; }
  void set_maps(const world::ScriptData* maps) { maps_ = maps; }  // where an egg came from
  void set_hats(HatScreen* hats) { hats_ = hats; }
  // Choose mode for a machine: cards that can't learn the move are marked.
  void set_teaching(uint16_t move) { teaching_ = move; }

  // After open() and set_state(): only uses the field move of Pokémon i, as the
  // ready menu does. The screen closes when that is over.
  void use_field_move(int i, uint32_t move) {
    cursor_ = i;
    quick_ = move;
    quick_on_ = true;
  }
  // The moves of Pokémon i that work on the map, in its own order (kMaxMoves at most).
  int field_moves_of(int i, uint32_t* out) {
    cursor_ = i;
    return field_moves(out);
  }

  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;
  ui::Screen* next() override {
    if (flying_) return town_map_;
    if (relearning_) return &relearn_;
    if (hatting_) return hats_;
    return naming_ >= 0 ? static_cast<ui::Screen*>(&keyboard_) : summary_;
  }

  // Choose mode: the picked index once the screen has closed, or -1.
  int chosen() const { return chosen_; }
  int cursor() const { return cursor_; }
  bool sheet_open() const { return sheet_; }
  int moving() const { return moving_; }
  // The row above the footer: field moves, then Change moves and Hat, n in all.
  // Kanto Classic has the first Pokémon on the left and the others in a column
  // on the right; the row is a block of its own below the first one.
  static bool kanto() { return ui::theme().look == ui::Look::KantoClassic; }
  static ui::Rect move_rect(int i, int n = 1) {
    if (kanto()) return rect_of(6 + (i & 1) * 74, 118 + (i >> 1) * 28, 71, 26);
    const int step = n > 5 ? 53 : n > 4 ? 63 : 79;
    return rect_of((n > 5 ? 2 : 4) + i * step, 172, step - (n > 5 ? 2 : 4), 28);
  }
  static ui::Rect change_rect(int i, int n) {
    ui::Rect r = move_rect(i, n);
    if (n <= 3 && !kanto()) r.w = 116;
    return r;
  }
  static ui::Rect hat_rect(int n, bool after_change) {
    ui::Rect r = move_rect(n - 1, n);
    if (n <= 3 && after_change && !kanto()) r.x += 41;  // Change moves is wider
    return r;
  }
  static ui::Rect card_rect(int i) {
    if (kanto()) return i == 0 ? rect_of(6, 22, 145, 93) : rect_of(156, 8 + (i - 1) * 38, 159, 35);
    return rect_of(8 + (i & 1) * 156, 28 + (i >> 1) * 60, 148, 56);
  }

 private:
  const mon::MonData* data_ = nullptr;
  mon::Party* party_ = nullptr;
  ui::SpriteSource* sprites_ = nullptr;
  SummaryScreen* summary_ = nullptr;
  const char* trainer_ = "";
  uint32_t trainer_id_ = 0;
  Mode mode_ = Mode::Browse;
  const char* prompt_ = "";
  int cursor_ = 0;
  int chosen_ = -1;
  int moving_ = -1;  // Switch: the card being moved
  bool sheet_ = false;
  KeyboardScreen keyboard_;
  RelearnScreen relearn_;
  bool relearning_ = false;
  HatScreen* hats_ = nullptr;
  const world::ScriptData* maps_ = nullptr;
  bool hatting_ = false;
  int naming_ = -1;  // the member the keyboard is naming
  bool can_flash() const;
  // The moves of the focused Pokémon that work on the map, in its own order.
  int field_moves(uint32_t* out) const;
  ui::Result use_move(uint32_t move);
  TownMapScreen* town_map_ = nullptr;
  uint32_t quick_ = 0;  // use_field_move(): the move still to use
  bool quick_on_ = false;
  uint32_t flying_ = 0;  // FLY or TELEPORT while the town map is open
  world::GameState* gs_ = nullptr;
  uint16_t teaching_ = mon::kNone16;
  MessageOverlay msg_;
};

}  // namespace pif::screens
