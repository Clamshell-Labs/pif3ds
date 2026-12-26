#pragma once
#include <cstdint>

#include "battle/fx_player.h"
#include "battle/session.h"
#include "mon/mon_data.h"
#include "screens/ball_throw.h"
#include "screens/keyboard.h"
#include "ui/screen.h"

// The battle (docs/TOUCH_UI.md 5.4). Top screen: both battlers, their HP
// boxes and the message line, nothing else. Bottom screen: whatever the
// engine is waiting for: tap-to-continue while messages play, the command
// panel (Fight / Bag / Pokémon / Run), the 2x2 move buttons, the party, the
// Bag's items, Yes/No, or the move to forget. Every button has its pad
// equivalent: D-pad focus, A picks, B goes back (or picks Run from the
// command panel, like upstream's command menu cursor).
//
// The screen steps the BattleSession once per frame; it pops itself after
// the battle has ended and its fade-out has played.
namespace pif::screens {

// Draws the game's own battle art (battle.pak) on the top screen.
class BattleArt {
 public:
  virtual ~BattleArt() = default;
  virtual const battle::FxPack* pack() const = 0;
  // The background and the ground both sides stand on; false if there is none.
  virtual bool backdrop() = 0;
  // Reads the pictures an animation needs; false if it can't.
  virtual bool prepare(const battle::FxAnim& a) = 0;
  virtual void plane(const battle::FxPlane& p) = 0;
  // handle: of the SpriteSource, for a battler's picture.
  virtual void sprite(const battle::FxSprite& s, int handle) = 0;
};

class BattleScreen : public ui::Screen {
 public:
  enum : ui::Id {
    kContinueId = 60, kFightId, kBagId, kPartyId, kRunId, kQuickId, kBackId, kInfoId, kYesId, kNoId,
    kPrevId, kNextId,
    kMove0 = 80, kMember0 = 90, kItem0 = 100, kForget0 = 140, kOption0 = 150, kShiftId = 160, kTarget0 = 170
  };
  enum class Panel : uint8_t { Wait, Message, Command, Fight, Target, Party, Bag, Confirm, Forget, Done };

  static constexpr int kMessageFrames = 90;  // a message closes by itself after 1.5 s
  static constexpr int kOutroFrames = 24;

  void open(battle::BattleSession* session, const mon::MonData* data, ui::SpriteSource* sprites,
            battle::Peer* peer);
  // Who makes the Pokédex page after a species' first catch; none: no page.
  using DexPage = ui::Screen* (*)(const mon::Pokemon& p, void* user);
  void set_dex(DexPage page, void* user) { dex_page_ = page, dex_user_ = user; }

  void set_art(BattleArt* art) { art_ = art; }

  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;
  ui::Screen* next() override { return next_; }  // naming a catch, or its Pokédex page

  Panel panel() const { return panel_; }
  // Layout, public for tests and the doc's table.
  static ui::Rect move_rect(int slot);
  static ui::Rect member_rect(int i);
  static ui::Rect target_rect(int battler, int side_size);
  // The HP box on the top screen: narrower rows when more stand on a side.
  static ui::Rect hp_rect(int battler, int side_size);

 private:
  void on_new_request(ui::Ui& ui, const battle::BattleSession::Request& r);
  void safari_panel(ui::Ui& ui);
  void command_panel(ui::Ui& ui, const battle::BattleSession::Request& r);
  uint32_t quick_ball(const battle::BattleSession::Request& r) const;  // 0: none
  void draw_balls(ui::Painter& p, int side, int x, int y) const;
  // The four big commands of the other styles (D-132): the text on each, its colour and its button.
  struct Command {
    ui::Id id;
    const char* label;
    uint32_t colour;
    bool disabled;
  };
  // The one picked, or -1.
  int command_buttons(ui::Ui& ui, const Command (&commands)[4]);
  bool quick_button(ui::Ui& ui, uint32_t ball);
  bool styled_commands(ui::Ui& ui, const battle::BattleSession::Request& r, uint32_t quick);  // true: answered
  void draw_move(ui::Painter& p, const battle::Move& m, ui::Rect r, bool usable, bool selected) const;
  void draw_move_info(ui::Painter& p, const battle::Move& m) const;
  void fight_panel(ui::Ui& ui, const battle::BattleSession::Request& r);
  void target_panel(ui::Ui& ui, const battle::BattleSession::Request& r);
  void party_panel(ui::Ui& ui, const battle::BattleSession::Request& r);
  void choice_panel(ui::Ui& ui, const battle::BattleSession::Request& r);
  void bag_panel(ui::Ui& ui);
  void confirm_panel(ui::Ui& ui);
  void forget_panel(ui::Ui& ui, const battle::BattleSession::Request& r);
  void throw_sound();
  bool anim_done(const battle::BattleSession::Request& r) const;
  int shown_hp(int idx) const;
  void hp_box(ui::Painter& p, int idx) const;
  void hp_box_styled(ui::Painter& p, int idx, ui::Rect r) const;
  void hp_box_pixel(ui::Painter& p, int idx, ui::Rect r) const;
  void backdrop_pixel(ui::Painter& p) const;
  battle::FxPoint stands_at(int idx) const;
  ui::Result answer(ui::Ui& ui);
  void start_effect(const battle::BattleSession::Request& r);
  int trio_part(int battler) const;
  void draw_effect(ui::Painter& p);
  void draw_ball(ui::Painter& p, const BallThrow::Pose& pose) const;
  void wrap_message(ui::Painter& p, const char* text);

  battle::BattleSession* s_ = nullptr;
  const mon::MonData* data_ = nullptr;
  ui::SpriteSource* sprites_ = nullptr;
  battle::Peer* peer_ = nullptr;
  BattleArt* art_ = nullptr;
  battle::FxPlayer fx_;
  BallThrow throw_;  // stays once it holds the Pokémon
  int throw_at_ = 0;  // the battler
  int pointed_ = -1;  // the battler under the cursor (Panel::Target)
  Panel panel_ = Panel::Wait;
  uint32_t serial_ = 0;
  int frame_ = 0;       // frames since the current request arrived
  int outro_ = 0;
  KeyboardScreen keyboard_;
  ui::Screen* next_ = nullptr;
  DexPage dex_page_ = nullptr;
  void* dex_user_ = nullptr;
  bool reading_ = false;  // that page is up for Req::DexEntry
  bool naming_ = false;  // the keyboard is up for Req::Name
  int info_slot_ = 0;   // the move told about while the cursor is elsewhere
  bool info_ = false;   // move details strip (Y)
  uint32_t last_ball_ = 0;  // quick throw (Y): the last ball thrown
  uint32_t pending_quick_ = 0;  // a quick throw waiting for the engine's Bag request
  // What the Bag has to use in battle, gathered when it opens: pages of one
  // pocket (battle::ItemPocket) each.
  static constexpr int kMaxItems = 120, kMaxPages = 20, kPageItems = 8;
  uint32_t items_[kMaxItems] = {};
  uint8_t page_first_[kMaxPages] = {}, page_pocket_[kMaxPages] = {};
  int item_n_ = 0, page_n_ = 0, page_ = 0;
  // The top-screen message, wrapped once per text.
  static constexpr int kLines = 3, kLineChars = 96;
  char lines_[kLines][kLineChars] = {};
  int line_n_ = 0;
  char wrapped_[battle::kMsgBytes] = {};
};

}  // namespace pif::screens
