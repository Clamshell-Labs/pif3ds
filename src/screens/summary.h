#pragma once
#include <cstdint>

#include "mon/fusion.h"
#include "mon/mon_data.h"
#include "mon/pokemon.h"
#include "screens/hat.h"
#include "screens/sprite_picker.h"
#include "ui/screen.h"

// Pokémon summary (docs/TOUCH_UI.md 5.3): the battler at 2x on the top
// screen; Info / Stats / Moves / Fusion tabs on the bottom. L/R, the footer
// arrows or a vertical swipe change Pokémon; a horizontal swipe or the D-pad
// on the tab bar changes tab; B or Back closes. Sprite, when other artists
// drew the Pokémon too, opens the picker.
namespace pif::screens {

class SummaryScreen : public ui::Screen {
 public:
  enum Tab : int { kInfo, kMemo, kStats, kMoves, kFusion };
  enum : ui::Id { kTabsId = 1, kBackId, kPrevId, kNextId, kSpriteId, kHatId, kMoveId0 = 10 };

  void open(const mon::MonData* data, mon::Party* party, ui::SpriteSource* sprites, int index,
            const char* trainer, uint32_t trainer_id);

  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;

  ui::Screen* next() override { return hatting_ ? static_cast<ui::Screen*>(hats_) : &picker_; }
  void set_hats(HatScreen* hats) { hats_ = hats; }
  void set_maps(const world::ScriptData* maps) { maps_ = maps; }  // the memo's places

  int index() const { return index_; }
  int tab() const { return tab_; }
  int selected_move() const { return move_; }

 private:
  void select(int index);
  int tab_count() const { return species_.fused() ? 5 : 4; }
  void draw_info(ui::Ui& ui);
  void draw_memo_page(ui::Ui& ui);
  void draw_stats(ui::Ui& ui);
  void draw_moves(ui::Ui& ui);
  void draw_fusion(ui::Ui& ui);
  const mon::Pokemon& mon() const { return party_->mons[index_]; }

  const mon::MonData* data_ = nullptr;
  mon::Party* party_ = nullptr;
  ui::SpriteSource* sprites_ = nullptr;
  const char* trainer_ = "";
  uint32_t trainer_id_ = 0;
  int index_ = 0;
  int tab_ = kInfo;
  int move_ = -1;  // move shown on the top screen (-1: none)
  mon::Species species_;
  SpritePicker picker_;
  HatScreen* hats_ = nullptr;
  const world::ScriptData* maps_ = nullptr;
  bool hatting_ = false;
  bool picking_ = false;     // the picker is open, or has just closed
  bool drawings_ = false;    // there is more than one to pick from
  static constexpr int kWrapLines = 6, kWrapChars = 64;
  uint32_t wrap_key_ = 0xFFFFFFFF;  // (index << 8) | move of the wrapped description
  int wrap_lines_ = 0;
  char wrap_[kWrapLines][kWrapChars] = {};
};

}  // namespace pif::screens
