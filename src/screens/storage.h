#pragma once
#include <cstdint>

#include "mon/mon_data.h"
#include "screens/choice.h"
#include "screens/common.h"
#include "screens/list_panel.h"
#include "ui/screen.h"
#include "world/game_state.h"
#include "world/script.h"
#include "world/storage.h"

// Bill's PC (PokemonStorageScreen, D-054 and D-103): a box of 6 x 5 and the
// party column on the bottom screen; the focused (or held) Pokémon large on
// the top. Three modes, as upstream's cursor has: tapping a Pokémon opens its
// menu, picks it up at once, or marks a corner of a selection. With something
// in hand a tap always puts it down (an occupied spot swaps). L/R, the arrows
// or a swipe change box, the title (X) opens the box's own menu. B puts what is
// held back, or leaves.
namespace pif::screens {

class BagScreen;
class DexSink;
class EvolutionScreen;
class FusionScreen;
class KeyboardScreen;
class SummaryScreen;

class StorageScreen : public ui::Screen {
 public:
  static constexpr int kCols = 6, kRows = 5, kCells = kCols * kRows, kPartyCells = 6;
  enum : ui::Id { kPrevId = 1, kNextId, kBackId, kTitleId, kModeId, kCell0 = 20, kParty0 = 60, kBox0 = 100, kPickId = 150, kPaper0 };
  enum class Mode : uint8_t { Menu, Quick, Select };

  // The screens the PC opens. One that is missing takes its command away.
  struct Links {
    SummaryScreen* summary = nullptr;
    FusionScreen* fusion = nullptr;
    EvolutionScreen* evolution = nullptr;
    DexSink* dex = nullptr;
    KeyboardScreen* keyboard = nullptr;
    BagScreen* bag = nullptr;  // its own: the Box Link opens the PC from the Bag
    const world::ScriptData* items = nullptr;  // with it
  };
  void connect(const Links& links) { links_ = links; }
  void open(world::GameState* gs, const mon::MonData* data, ui::SpriteSource* sprites);

  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;
  ui::Screen* next() override { return next_; }

  int box() const { return gs_ ? gs_->current_box : 0; }
  int cursor() const { return cur_; }  // 0..29 box cells, 30..35 party
  Mode mode() const { return mode_; }
  const world::PokemonStorage& storage() const { return st_; }
  const MessageOverlay& message() const { return msg_; }
  const char* question() const { return n_choices_ ? question_ : ""; }
  static ui::Rect cell_rect(int i) { return rect_of(4 + (i % kCols) * 42, 32 + (i / kCols) * 32, 40, 30); }
  static ui::Rect party_rect(int i) { return rect_of(262, 32 + i * 27, 54, 25); }
  static ui::Rect box_rect(int i) { return rect_of(4 + (i % 8) * 39, 32 + (i / 8) * 34, 37, 32); }

 private:
  // Every command of every menu here.
  enum class Do : uint8_t {
    Nothing, Move, Summary, Fuse, Unfuse, Reverse, ReverseYes, Nickname, Store, Withdraw, Item, TakeItem, Release,
    ReleaseYes, GroupMove, GroupSort, GroupRelease, GroupReleaseSure, GroupReleaseYes, SortBy, SortUp, SortDown, Jump,
    SelectAll, NameBox, Wallpaper, Splicers, FuseNow, FuseSwap, FuseStop
  };
  enum class Boxes : uint8_t { No, Jump, Deposit };
  enum class Back : uint8_t { No, Summary, Nickname, BoxName, Fusion, Item };  // what next_ was opened for

  world::BoxLoc loc(int c) const { return c < kCells ? world::BoxLoc{box(), c} : world::BoxLoc{-1, c - kCells}; }
  bool holding() const { return st_.holding() || st_.group_count() > 0; }
  const char* name_of(const mon::Pokemon& p);  // lasts until the next call
  void ask(const char* fmt, const char* a = nullptr);
  void choice(const char* label, Do what, int value = 0);
  void yes_no(Do yes);
  bool refused(world::PokemonStorage::Result r);  // says why; false when it went well
  void change_box(int by);
  void tapped(int c);
  void open_menu();
  void open_box_menu();
  void open_group_menu();
  void put_back();
  bool act(Do what, int value);  // true: next_ should open
  bool push(ui::Screen* s, Back back);
  void returned();
  void update_boxes(ui::Ui& ui);
  void open_papers(ui::Ui& ui);
  void update_papers(ui::Ui& ui);
  void move_cursor(int dx, int dy);
  void draw_top_pixel(ui::Painter& p, const mon::Pokemon* m);

  world::GameState* gs_ = nullptr;
  const mon::MonData* data_ = nullptr;
  ui::SpriteSource* sprites_ = nullptr;
  Links links_;
  world::PokemonStorage st_;
  int cur_ = 0;
  Mode mode_ = Mode::Menu;
  int anchor_ = -1;         // Select: the first corner
  uint32_t selected_ = 0;   // and the places chosen, in selected_box_
  int selected_box_ = 0;
  world::BoxLoc at_;        // the Pokémon the menu is about
  Boxes boxes_ = Boxes::No;
  int focused_box_ = -1;
  bool papering_ = false;   // choosing the box's wallpaper
  bool opening_papers_ = false;
  ListPanel papers_;
  uint8_t paper_[world::GameState::kWallpapers] = {};  // the ones to choose from
  int paper_n_ = 0;
  uint32_t fuse_item_ = 0;  // the held Pokémon waits for its partner
  world::SortBy sort_ = world::SortBy::Number;
  // The question on screen and its answers.
  char question_[96] = {};
  const char* labels_[Prompt::kMaxChoices] = {};
  Do does_[Prompt::kMaxChoices] = {};
  int values_[Prompt::kMaxChoices] = {};
  int n_choices_ = 0;
  uint32_t serial_ = 0;
  char splicer_labels_[3][32] = {};
  uint32_t splicers_[3] = {};
  ChoicePanel panel_;
  MessageOverlay msg_;
  ui::Screen* next_ = nullptr;
  Back back_ = Back::No;
  mon::Party shown_;  // the boxed Pokémon on the summary screen
};

}  // namespace pif::screens
