#pragma once
#include <cstdint>
#include <vector>

#include "mon/dex_pack.h"
#include "mon/mon_data.h"
#include "screens/keyboard.h"
#include "screens/sprite_picker.h"
#include "ui/screen.h"
#include "world/game_state.h"

// The Pokédex (UI_Pokedex_Main, UI_Pokedex_Entry): every species and fusion
// seen, in number order, with a search by name or number; then a page for one,
// with the entry players wrote for the drawing shown.
namespace pif::screens {

class PokedexScreen : public ui::Screen {
 public:
  enum : ui::Id { kTabsId = 1, kBackId, kSearchId, kPrevId, kNextId, kSpriteId, kEntryId, kRow0 = 20 };
  static constexpr int kRows = 5;
  using CryFn = void (*)(uint32_t species, void* user);

  // texts may be closed (packs from an older converter): no entries then.
  void open(const mon::MonData* data, const world::GameState* gs, const mon::DexPack* texts, ui::SpriteSource* sprites,
            CryFn cry, void* user);
  // One species' page alone, as after its first catch.
  void open_entry(const mon::MonData* data, const world::GameState* gs, const mon::DexPack* texts,
                  ui::SpriteSource* sprites, uint32_t species, uint8_t pick, CryFn cry, void* user);

  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;
  ui::Screen* next() override { return next_; }

  static ui::Rect row_rect(int k) { return ui::Rect{8, static_cast<int16_t>(36 + k * 33), 284, 31}; }
  int count() const { return static_cast<int>(list_.size()); }
  uint32_t selected() const { return list_.empty() ? 0 : list_[static_cast<size_t>(cursor_)]; }
  bool on_page() const { return page_; }
  const mon::DexText& entry() const { return text_; }

 private:
  void start(const mon::MonData* data, const world::GameState* gs, const mon::DexPack* texts, ui::SpriteSource* sprites,
             CryFn cry, void* user);
  void fill();  // list_ from the tab and the search
  void set_cursor(int c, ui::Ui& ui);
  void select();             // cursor_ moved: compose its species
  void show_page(ui::Ui& ui);  // its page opens, or turns to another one
  void load_text(int which);
  ui::Result update_list(ui::Ui& ui);
  ui::Result update_page(ui::Ui& ui);

  const mon::MonData* data_ = nullptr;
  const world::GameState* gs_ = nullptr;
  const mon::DexPack* texts_ = nullptr;
  ui::SpriteSource* sprites_ = nullptr;
  CryFn cry_ = nullptr;
  void* user_ = nullptr;
  mon::Rng rng_;
  std::vector<uint32_t> list_;
  int tab_ = 0, cursor_ = 0, scroll_ = 0;
  int seen_ = 0;
  char search_[KeyboardScreen::kMaxText + 1] = {};
  bool page_ = false, only_ = false;
  mon::Species sp_;
  bool have_ = false;  // sp_ is the selected species
  uint8_t pick_ = 0;
  mon::DexText text_;
  bool wrap_ = false;  // text_ is new
  static constexpr int kLines = 9, kLineChars = 128;
  char lines_[kLines][kLineChars] = {};
  int line_n_ = 0;
  ui::Screen* next_ = nullptr;
  KeyboardScreen keyboard_;
  SpritePicker picker_;
};

}  // namespace pif::screens
