#pragma once
#include <cstdint>

#include "mon/mon_data.h"
#include "screens/choice.h"
#include "screens/common.h"
#include "screens/list_panel.h"
#include "ui/screen.h"
#include "world/game_state.h"
#include "world/script.h"

// The PC (016_UI/019_UI_PC.rb): "Which PC should be accessed?" with the Pokémon
// boxes, the player's own PC (item storage and mailbox) and the Wallpaper
// Lottery. The PC in the player's room is only their own one.
namespace pif::screens {

class BagScreen;
class PartyScreen;
class StorageScreen;

class PcScreen : public ui::Screen {
 public:
  enum : ui::Id { kBackId = 1, kUseId, kMinusId, kPlusId, kRow0 = 20 };
  enum class Step : uint8_t { Pcs, Own, Items, Withdraw, Toss, Lottery, Prize, Over };

  // bag: one of its own, for choosing what to deposit.
  void connect(StorageScreen* boxes, BagScreen* bag, PartyScreen* party) { boxes_ = boxes, bag_ = bag, party_ = party; }
  void open(world::GameState* gs, const world::ScriptData* items, const mon::MonData* data, ui::SpriteSource* sprites, bool own);
  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;
  ui::Screen* next() override { return next_; }

  Step step() const { return step_; }
  const MessageOverlay& message() const { return msg_; }

 private:
  static constexpr int kLotteryFrames = 98;  // pbWait(8), the sound, pbWait(90)
  void go(Step s);
  void choice(const char* label);
  int choose(ui::Ui& ui, const char* question);  // the option picked, -1: none yet; B is the last one
  void glitch();
  ui::Result update_menu(ui::Ui& ui);
  void lottery(int option);
  // The list of stored items, to withdraw or to toss.
  void update_list(ui::Ui& ui);
  void picked(uint32_t item);
  void ask_quantity(uint32_t item, int max);
  void update_quantity(ui::Ui& ui);
  void finish(int n);  // moves or throws away n of item_
  void draw_item(ui::Painter& p, uint32_t item);

  world::GameState* gs_ = nullptr;
  const world::ScriptData* items_ = nullptr;
  const mon::MonData* data_ = nullptr;
  ui::SpriteSource* sprites_ = nullptr;
  StorageScreen* boxes_ = nullptr;
  BagScreen* bag_ = nullptr;
  PartyScreen* party_ = nullptr;
  ui::Screen* next_ = nullptr;
  bool own_ = false;         // the PC at home
  Step step_ = Step::Pcs;
  bool depositing_ = false;  // the Bag is open, or what it gave is being put away
  bool sure_ = false;        // "Is it OK to throw away...?"
  const char* labels_[Prompt::kMaxChoices] = {};
  int n_choices_ = 0;
  uint32_t serial_ = 0;
  char owner_[world::GameState::kNameLen + 8] = {};
  char question_[128] = {};
  char second_[160] = {};    // the message after the one on screen
  ChoicePanel panel_;
  ListPanel list_;
  MessageOverlay msg_;
  uint32_t item_ = 0;        // the item the number is about
  int max_ = 0, number_ = 0;
  int prize_ = -1, frame_ = 0;
  uint32_t wrap_item_ = 0;
  int wrap_n_ = 0;
  char wrap_[6][112] = {};
};

}  // namespace pif::screens
