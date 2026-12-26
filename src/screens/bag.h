#pragma once
#include <cstdint>

#include "mon/mon_data.h"
#include "screens/choice.h"
#include "screens/common.h"
#include "screens/evolution.h"
#include "screens/fusion.h"
#include "screens/party.h"
#include "screens/quest_log.h"
#include "screens/town_map.h"
#include "ui/screen.h"
#include "world/game_state.h"
#include "world/script.h"

// Bag (docs/TOUCH_UI.md 5.7): pocket tabs and a five-row list on the
// bottom, the focused item's name and description on the top screen. Use
// on medicine opens the party in Choose mode; items that act on the map (the
// bike, rods, Escape Rope, Honey) close the Bag and leave the work to
// World::use_field_item; Sort orders the pocket and Toss throws items away; Give hands the item to a Pokémon to hold.
// DNA Splicers open the fusion screen instead.
namespace pif::screens {

class StorageScreen;

class BagScreen : public ui::Screen {
 public:
  static constexpr int kPockets = 8, kRows = 5, kMaxShown = 256;
  enum : ui::Id { kTabsId = 1, kBackId, kUseId, kUpId, kDownId, kGiveId, kSortId, kTossId, kMinusId, kPlusId, kOkId, kRegisterId, kRow0 = 20 };

  void open(world::GameState* gs, const world::ScriptData* items, const mon::MonData* data, PartyScreen* party,
            ui::SpriteSource* sprites, FusionScreen* fusion = nullptr, EvolutionScreen* evo = nullptr, DexSink* dex = nullptr);
  // For the Town Map and the Teleporter.
  void set_town_map(TownMapScreen* m) { town_map_ = m; }

  // For the Notebook and the Devon Scope.
  void set_quest_log(QuestLogScreen* q) { quests_ = q; }
  // What the Box Link opens.
  void set_pc(StorageScreen* pc) { pc_ = pc; }
  // After open(): only picks an item for a Pokémon to hold (from the PC).
  void choose_to_give();
  // After open(): only picks an item to put in the player's PC.
  void choose_to_deposit() { choosing_ = depositing_ = true; }
  uint32_t chosen_item() const { return chosen_; }  // 0 = none

  // After open(): only uses the item, as the ready menu does. The screen
  // closes when that is over.
  void use_item(uint32_t item);
  // pbCanRegisterItem?: it does something on the map without a Pokémon picked first.
  static bool can_register(uint32_t item);

  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;
  ui::Screen* next() override { return next_ ? next_ : party_; }

  int pocket() const { return pocket_; }  // 1-based, as upstream
  int shown() const { return n_; }
  uint32_t selected_item() const { return cursor_ < n_ ? gs_->bag_item(index_[cursor_]) : 0; }
  const MessageOverlay& message() const { return msg_; }
  static ui::Rect button_rect(int i) { return rect_of(6 + 62 * i, 208, 60, 28); }  // Back, Sort, Give, Toss, Use
  // The same with Register between Toss and Use, for items that can be registered.
  static ui::Rect button_rect_of_six(int i) {
    constexpr int kX[] = {6, 60, 106, 152, 198, 264}, kW[] = {50, 42, 42, 42, 62, 50};
    return rect_of(kX[i], 208, kW[i], 28);
  }
  static ui::Rect row_rect(int k) { return rect_of(8, 36 + k * 33, 284, 31); }

 private:
  void refresh();
  void set_cursor(int c, ui::Ui& ui);
  void finish_teaching(int slot);
  const char* item_label(uint32_t item) const;
  // What a press of Use or Give leads to.
  enum class Go : uint8_t { Stay, Push, Close };
  Go use_selected();
  Go give_selected();
  bool party_picked(int i, ui::Ui& ui);  // true: next_ should open
  bool can_give(uint32_t item) const;
  void finish_medicine(int move);
  void finish_giving();
  // On a Pokémon, for the items that are no medicine. True: next_ should open.
  bool use_special(uint32_t item, mon::Pokemon& m, const char* name);
  bool reverse_fusion();
  void change_ability(int choice);
  bool use_at_once(uint32_t item);  // items for nobody in particular; true if it was one
  void use_sacred_ash();
  enum class Ask : uint8_t { None, Forget, MedicineMove, SwitchItems, Reverse, Ability, Sort, Toss };
  void start_ask(Ask a);
  // Sorting a pocket (PokemonBag#sort_pocket_...): the same way again turns it round.
  enum class Order : uint8_t { None, Name, Quantity, Number, Type };
  int sort_orders(Order* out) const;  // those that suit the pocket
  void sort_pocket(Order by);
  bool can_toss(uint32_t item) const;
  void start_toss();
  void ask_toss();
  void toss();
  void update_quantity(ui::Ui& ui);

  world::GameState* gs_ = nullptr;
  const world::ScriptData* items_ = nullptr;
  const mon::MonData* data_ = nullptr;
  PartyScreen* party_ = nullptr;
  FusionScreen* fusion_ = nullptr;
  StorageScreen* pc_ = nullptr;
  QuestLogScreen* quests_ = nullptr;
  bool choosing_ = false;    // choose_to_give(), choose_to_deposit()
  bool depositing_ = false;  // the latter
  enum class Quick : uint8_t { No, Start, Running };
  Quick quick_ = Quick::No;  // use_item()
  uint32_t chosen_ = 0;
  TownMapScreen* town_map_ = nullptr;
  bool teleporting_ = false;  // the town map is open for the Teleporter
  ui::Screen* next_ = nullptr;  // the screen use_selected() opened
  ui::SpriteSource* sprites_ = nullptr;
  int pocket_ = 1;
  int index_[kMaxShown] = {};  // bag slots in this pocket
  int n_ = 0;
  int cursor_ = 0, scroll_ = 0;
  uint32_t using_ = 0;  // item waiting for the party pick
  // Teaching a TM or HM: the move, the Pokémon, and the question which of
  // its four moves to forget.
  uint16_t teach_move_ = mon::kNone16;
  int teach_slot_ = -1;
  bool giving_ = false;
  uint32_t asked_item_ = 0;  // item of the question on screen
  Ask asking_ = Ask::None;
  Ask after_msg_ = Ask::None;  // asked once the message closes
  EvolutionScreen* evo_ = nullptr;
  DexSink* dex_ = nullptr;
  uint32_t ask_serial_ = 0;
  char question_[96] = {};           // Reverse, Ability, Toss
  bool tossing_ = false;             // choosing how many
  int toss_n_ = 1;
  Order sorted_by_ = Order::None;
  int sorted_pocket_ = 0;
  bool descending_ = false;
  uint8_t abilities_[4] = {};
  int ability_n_ = 0;
  ChoicePanel choices_;
  uint32_t bag_rev_ = 0;
  MessageOverlay msg_;
  static constexpr int kWrapLines = 7, kWrapChars = 112;
  uint32_t wrap_item_ = 0xFFFFFFFF;
  int wrap_n_ = 0;
  char wrap_[kWrapLines][kWrapChars] = {};
};

}  // namespace pif::screens
