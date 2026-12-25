#pragma once
#include <cstdint>

#include "mon/mon_data.h"
#include "mon/pokemon.h"
#include "screens/choice.h"
#include "screens/common.h"
#include "ui/screen.h"

// Change moves, from the party (pbRememberMoves): the moves a Pokémon once
// knew, to take up again. The list on the bottom, the focused move's details
// on the top screen; a Pokémon with four moves is asked which to forget.
namespace pif::screens {

class RelearnScreen : public ui::Screen {
 public:
  static constexpr int kRows = 5;
  enum : ui::Id { kBackId = 1, kTeachId, kRow0 = 20 };

  // False if there is nothing to remember.
  bool open(const mon::MonData* data, mon::Pokemon* p, ui::SpriteSource* sprites);
  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;

  int shown() const { return n_; }
  uint16_t selected() const { return cursor_ < n_ ? moves_[cursor_] : mon::kNone16; }
  bool asking() const { return asking_; }
  const MessageOverlay& message() const { return msg_; }
  static ui::Rect row_rect(int k) { return rect_of(8, 30 + k * 34, 284, 32); }

 private:
  void set_cursor(int c, ui::Ui& ui);
  void teach(int slot);
  const char* name() const;

  const mon::MonData* data_ = nullptr;
  mon::Pokemon* mon_ = nullptr;
  ui::SpriteSource* sprites_ = nullptr;
  mon::Species species_;
  uint16_t moves_[mon::kMaxLearned] = {};
  int n_ = 0;
  int cursor_ = 0, scroll_ = 0;
  bool asking_ = false;
  bool done_ = false;  // it learned one: closes with the message
  uint32_t serial_ = 0;
  ChoicePanel choices_;
  MessageOverlay msg_;
  static constexpr int kWrapLines = 6, kWrapChars = 64;
  uint16_t wrapped_ = mon::kNone16;
  int wrap_n_ = 0;
  char wrap_[kWrapLines][kWrapChars] = {};
};

}  // namespace pif::screens
