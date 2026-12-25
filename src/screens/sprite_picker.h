#pragma once
#include <cstdint>

#include "ui/screen.h"

// Which of a Pokémon's drawings to show (UI_Pokedex_SpritesPage.rb): the main
// one and every alternate, six to a page at 1x; the focused one is on the top
// screen at 2x with its artist. A tap or A picks it at once, B goes back.
namespace pif::screens {

class SpritePicker : public ui::Screen {
 public:
  enum : ui::Id { kBackId = 300, kPrevId, kNextId, kCell0 = 310 };
  static constexpr int kPerPage = 6;

  // Whether there is anything to choose.
  static bool choices(ui::SpriteSource* sprites, uint16_t body, uint16_t head) {
    return sprites && sprites->alternates(body, head, nullptr, 0) > 0;
  }
  void open(ui::SpriteSource* sprites, uint16_t body, uint16_t head, uint8_t pick, const char* name, uint8_t shiny = 0);

  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;

  uint8_t pick() const { return picks_[picked_]; }
  int count() const { return n_; }
  int page() const { return page_; }
  static ui::Rect cell_rect(int i);

 private:
  int pages() const { return (n_ + kPerPage - 1) / kPerPage; }
  void turn(ui::Ui& ui, int by);

  ui::SpriteSource* sprites_ = nullptr;
  uint16_t body_ = 0, head_ = 0;
  uint8_t shiny_ = 0;
  char name_[64] = {};
  uint8_t picks_[256] = {};  // [0] is the main one
  int n_ = 1, picked_ = 0, shown_ = 0, page_ = 0;
};

}  // namespace pif::screens
