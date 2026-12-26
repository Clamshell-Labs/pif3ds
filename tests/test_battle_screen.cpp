// The battle screen (screens/battle.h) driven like a player would: taps
// through the touch tracker and D-pad / A / B actions, with a recording
// painter instead of the GPU.
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "battle/session.h"
#include "fixture_files.h"
#include "mon/pokemon.h"
#include "screens/ball_throw.h"
#include "screens/battle.h"
#include "screens/evolution.h"
#include "screens/fusion.h"
#include "core/symbol.h"
#include "world/game_state.h"
#include "layout_check.h"
#include "test.h"
#include "ui/screen.h"
#include "ui/touch.h"
#include "ui/ui.h"

using namespace pif;
using namespace pif::ui;
using battle::operator""_h;
using screens::BattleScreen;

namespace {
class TextPainter : public Painter {
 public:
  void rect(float, float, float, float, uint32_t, float) override {}
  void text(float, float, const char* s, float, uint32_t, Align, float) override {
    if (texts.size() < 512) texts.emplace_back(s);
  }
  float text_width(const char* s, float scale) override { return std::strlen(s) * 12.0f * scale; }
  void battler(int h, float, float, float, bool mirror, float) override { (mirror ? back : front) = h; }
  void pixmap(uint64_t key, float x, float y, float) override {
    if (key == 0x57A20001ull && stars.size() < 64) stars.emplace_back(x, y);
  }
  bool has(const char* s) const {
    for (const auto& t : texts)
      if (t.find(s) != std::string::npos) return true;
    return false;
  }
  bool still_part(uint32_t name, float x, float y, int, int, int, int, float) override {
    still = name, still_x = x, still_y = y;
    return true;
  }
  std::vector<std::string> texts;
  std::vector<std::pair<float, float>> stars;  // of shiny Pokémon
  int front = -1, back = -1;
  uint32_t still = 0;
  float still_x = 0, still_y = 0;
};

struct Sprites : SpriteSource {
  int battler(uint16_t body, uint16_t head, uint8_t pick = 0, uint8_t shiny = 0) override {
    return shiny * 100000000 + pick * 1000000 + body * 1000 + head;
  }
};

class Bag : public battle::Peer {
 public:
  mon::Party* party = nullptr;
  int balls = 0;
  int potions = 0;
  int& count(uint32_t i) { return i == "POTION"_h ? potions : balls; }
  bool has_item(uint32_t i) override { return (i == "POKEBALL"_h || i == "POTION"_h) && count(i) > 0; }
  int quantity(uint32_t i) override { return has_item(i) ? count(i) : 0; }
  void consume_item(uint32_t i) override { --count(i); }
  void return_item(uint32_t i) override { ++count(i); }
  const char* item_name(uint32_t i) override { return i == "POTION"_h ? "Potion" : "Pok\xC3\xA9 Ball"; }
  bool owned(uint32_t) override { return false; }
  int owned_count() override { return 0; }
  bool storage_full() override { return false; }
  int store_pokemon(const mon::Pokemon& p) override { return party->add(p) ? -1 : 0; }
};

struct Driver {
  TextPainter p;
  Ui ui;
  TouchTracker tt;
  BottomStack stack;
  int frames = 0;
  void step(Act a = Act::None) {
    InputFrame f;
    f.act = a;
    f.touch = tt.touch();
    p.texts.clear();
    p.stars.clear();
    ui.begin(f, p);
    stack.update(ui);
    ui.end();
    if (Screen* s = stack.top()) s->draw_top(p);
    ++frames;
    // The tracker's one-frame states (tap, release) last one frame.
    if (tt.touch().released) tt.feed(false, 0, 0);
  }
  void tap(int x, int y) {
    tt.feed(true, x, y);
    step();
    tt.feed(true, x, y);
    step();
    tt.feed(false, 0, 0);
    step();
  }
};

bool load_fixture(std::vector<uint8_t>& bytes, PackView& pack) {
  const char* dir = std::getenv("PIF_FIXTURE_DIR");
  if (!dir) return false;
  char path[512];
  std::snprintf(path, sizeof path, "%s/data.pak", dir);
  return fixture::read_all(path, bytes) && pack.open(bytes.data(), bytes.size(), PackKind::Data) == PackError::None;
}
}  // namespace

// Each style lays out the commands and the moves in its own way (D-132).
PIF_TEST(battle_screen_works_in_every_style) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load_fixture(bytes, pack)) return;
  static mon::MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  mon::Rng rng;
  mon::Party party;
  mon::Pokemon me, wild;
  mon::create_pokemon(d, 2, 5, 1, rng, &me);
  mon::create_pokemon(d, 1, 3, 0, rng, &wild);
  party.add(me);
  party.add(me);
  Bag bag;
  bag.party = &party;
  bag.balls = 5;
  int32_t money = 0;
  static battle::BattleSession s;
  battle::BattleSetup setup;
  setup.data = &d;
  setup.peer = &bag;
  setup.party = party.mons;
  setup.party_count = party.count;
  setup.player_name = "Red";
  setup.money = &money;
  setup.foe = &wild;
  setup.foe_count = 1;
  setup.seed = 11;
  PIF_EXPECT_EQ(s.begin(setup), true);
  Sprites sprites;
  static BattleScreen scr;
  scr.open(&s, &d, &sprites, &bag);
  Driver dr;
  dr.stack.push(&scr, dr.ui);
  const auto at = [&](BattleScreen::Panel p, const char* what, int buttons) {
    for (int i = 0; i < 2000 && scr.panel() != p; ++i) dr.step();
    dr.step();
    PIF_EXPECT_EQ(scr.panel() == p, true);
    PIF_EXPECT_EQ(dr.ui.widget_count(), buttons);
    test::expect_good_layout(dr.ui, what);
  };
  for (int style = 0; style < kThemeStyles; ++style) {
    set_theme_style(style);
    const bool tells = style >= 2;  // about the move under the cursor, without a button for it
    at(BattleScreen::Panel::Command, "commands", 5);
    dr.step(Act::Confirm);  // Fight
    at(BattleScreen::Panel::Fight, "moves", tells ? 3 : 4);
    if (tells) PIF_EXPECT_EQ(dr.p.has("Physical"), true);
    dr.step(Act::Cancel);
    at(BattleScreen::Panel::Command, "commands", 5);
    dr.ui.focus(BattleScreen::kPartyId);
    dr.step(Act::Confirm);
    at(BattleScreen::Panel::Party, "party", 3);
    dr.step(Act::Cancel);
    at(BattleScreen::Panel::Command, "commands", 5);
    dr.step(Act::Cancel);  // B goes to Run first
    PIF_EXPECT_EQ(dr.ui.focused(), BattleScreen::kRunId);
    dr.ui.focus(BattleScreen::kFightId);
  }
  set_theme_style(0);
}

PIF_TEST(battle_screen_plays_a_wild_battle_by_touch) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load_fixture(bytes, pack)) return;
  static mon::MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  mon::Rng rng;
  mon::Party party;
  mon::Pokemon me, wild;
  mon::create_pokemon(d, 2, 5, 1, rng, &me);
  mon::create_pokemon(d, 1, 3, 0, rng, &wild);
  wild.hp = 1;
  party.add(me);
  Bag bag;
  bag.party = &party;
  bag.balls = 5;
  int32_t money = 0;
  static battle::BattleSession s;
  battle::BattleSetup setup;
  setup.data = &d;
  setup.peer = &bag;
  setup.party = party.mons;
  setup.party_count = party.count;
  setup.player_name = "Red";
  setup.money = &money;
  setup.foe = &wild;
  setup.foe_count = 1;
  setup.seed = 11;
  PIF_EXPECT_EQ(s.begin(setup), true);
  Sprites sprites;
  static BattleScreen scr;
  scr.open(&s, &d, &sprites, &bag);
  Driver dr;
  dr.stack.push(&scr, dr.ui);
  // Messages close by themselves; wait for the command panel.
  while (scr.panel() != BattleScreen::Panel::Command && dr.frames < 2000) dr.step();
  PIF_EXPECT_EQ(scr.panel() == BattleScreen::Panel::Command, true);
  dr.step();  // the question comes up as the last thing ends, its buttons a frame later
  PIF_EXPECT_EQ(dr.p.has("What will Birdo do?"), true);
  PIF_EXPECT_EQ(dr.p.has("FIGHT"), true);
  PIF_EXPECT_EQ(dr.p.has("Pok\xC3\xA9 Ball x5"), true);  // quick throw in wild battles
  PIF_EXPECT_EQ(dr.p.front, 1000);  // the wild Leafo
  PIF_EXPECT_EQ(dr.p.back, 2000);   // Birdo, mirrored
  // Focus graph: FIGHT -> Bag (down) -> Pokémon (right) -> Run area (down).
  PIF_EXPECT_EQ(dr.ui.focused(), BattleScreen::kFightId);
  PIF_EXPECT_EQ(dr.ui.neighbour(BattleScreen::kFightId, Act::Down), BattleScreen::kBagId);
  PIF_EXPECT_EQ(dr.ui.neighbour(BattleScreen::kBagId, Act::Right), BattleScreen::kPartyId);
  // B moves the cursor to Run first (it doesn't run yet).
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(scr.panel() == BattleScreen::Panel::Command, true);
  PIF_EXPECT_EQ(dr.ui.focused(), BattleScreen::kRunId);
  // Tap FIGHT, then B goes back to the commands.
  dr.tap(160, 60);
  dr.step();  // the engine answers with the move menu next frame
  PIF_EXPECT_EQ(scr.panel() == BattleScreen::Panel::Fight, true);
  PIF_EXPECT_EQ(dr.p.has("Tackle"), true);
  PIF_EXPECT_EQ(dr.p.has("PP 35/35"), true);
  dr.step(Act::Cancel);
  dr.step();
  PIF_EXPECT_EQ(scr.panel() == BattleScreen::Panel::Command, true);
  // Fight again and tap the first move: Leafo (1 HP) faints, EXP, the end.
  dr.tap(160, 60);
  dr.step();
  const Rect m0 = BattleScreen::move_rect(0);
  dr.tap(m0.cx(), m0.cy());
  bool saw_hp_anim = false;
  while (!dr.stack.empty() && dr.frames < 5000) {
    if (s.request().kind == battle::BattleSession::Req::Anim && s.request().anim == battle::BattleSession::Anim::Hp)
      saw_hp_anim = true;
    dr.step();
  }
  PIF_EXPECT_EQ(dr.stack.empty(), true);
  PIF_EXPECT_EQ(s.decision(), 1);
  PIF_EXPECT_EQ(saw_hp_anim, true);
  PIF_EXPECT_EQ(party.mons[0].exp > me.exp, true);
}

// D-092: a Potion from the Bag, and a trainer with one of their own.
PIF_TEST(battle_items_heal_both_sides) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load_fixture(bytes, pack)) return;
  static mon::MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  mon::Rng rng;
  mon::Party party;
  mon::Pokemon me, foe;
  mon::create_pokemon(d, 2, 40, 1, rng, &me);
  mon::create_pokemon(d, 1, 40, 0, rng, &foe);
  foe.hp = 5;
  me.hp = 30;
  party.add(me);
  Bag bag;
  bag.party = &party;
  bag.balls = 5;
  bag.potions = 2;
  int32_t money = 0;
  static battle::BattleSession s;
  battle::Trainer trainer;
  std::snprintf(trainer.full_name, sizeof trainer.full_name, "Lass Mimi");
  trainer.skill = 40;
  trainer.items[0] = "MAXPOTION"_h;
  trainer.item_count = 1;
  battle::BattleSetup setup;
  setup.data = &d;
  setup.peer = &bag;
  setup.party = party.mons;
  setup.party_count = party.count;
  setup.player_name = "Red";
  setup.money = &money;
  setup.foe = &foe;
  setup.foe_count = 1;
  setup.trainer = &trainer;
  setup.seed = 11;
  PIF_EXPECT_EQ(s.begin(setup), true);
  Sprites sprites;
  static BattleScreen scr;
  scr.open(&s, &d, &sprites, &bag);
  Driver dr;
  dr.stack.push(&scr, dr.ui);
  auto wait = [&](BattleScreen::Panel p) {
    const int limit = dr.frames + 2000;
    while (scr.panel() != p && dr.frames < limit) dr.step();
    PIF_EXPECT_EQ(scr.panel() == p, true);
  };
  wait(BattleScreen::Panel::Command);
  dr.tap(80, 155);  // Bag
  wait(BattleScreen::Panel::Bag);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("HP/PP"), true);
  PIF_EXPECT_EQ(dr.p.has("Potion x2"), true);
  dr.tap(80, 50);
  wait(BattleScreen::Panel::Party);
  dr.tap(80, 40);
  wait(BattleScreen::Panel::Command);
  PIF_EXPECT_EQ(bag.potions, 1);
  PIF_EXPECT_EQ(bag.balls, 5);
  PIF_EXPECT_EQ(s.battle().foe_item_count[0], 0);
  PIF_EXPECT_EQ(s.battle().battlers[1].hp, s.battle().battlers[1].totalhp);
}

// Two trainers against the player and a partner: orders for the player's own
// Pokémon only, a target to pick, and everyone's names where they stand.
PIF_TEST(battle_screen_double_battle_with_a_partner) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load_fixture(bytes, pack)) return;
  static mon::MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  mon::Rng rng;
  mon::Party party;
  mon::Pokemon me, foe1, foe2, ally;
  mon::create_pokemon(d, 2, 40, 1, rng, &me);
  mon::Pokemon low;  // for its Tackle
  mon::create_pokemon(d, 2, 5, 1, rng, &low);
  me.moves[0] = low.moves[0], me.pp[0] = low.pp[0];
  mon::create_pokemon(d, 1, 8, 0, rng, &foe1);
  mon::create_pokemon(d, 1, 9, 0, rng, &foe2);
  mon::create_pokemon(d, 2, 6, 0, rng, &ally);
  foe1.hp = foe2.hp = 2;
  std::snprintf(foe1.nickname, sizeof foe1.nickname, "Ann");
  std::snprintf(foe2.nickname, sizeof foe2.nickname, "Bea");
  std::snprintf(ally.nickname, sizeof ally.nickname, "Cal");
  party.add(me);
  Bag bag;
  bag.party = &party;
  int32_t money = 0;
  static battle::BattleSession s;
  static battle::Trainer one, two, partner;
  std::snprintf(one.full_name, sizeof one.full_name, "Lass Mimi");
  std::snprintf(two.full_name, sizeof two.full_name, "Lass Joy");
  std::snprintf(partner.full_name, sizeof partner.full_name, "Friend Bill");
  one.base_money = two.base_money = 10;
  battle::BattleSetup setup;
  setup.data = &d;
  setup.peer = &bag;
  setup.party = party.mons;
  setup.party_count = party.count;
  setup.player_name = "Red";
  setup.money = &money;
  setup.foe = &foe1;
  setup.foe_count = 1;
  setup.trainer = &one;
  setup.trainer2 = &two;
  setup.foe2 = &foe2;
  setup.foe2_count = 1;
  setup.partner = &partner;
  setup.partner_party = &ally;
  setup.partner_count = 1;
  setup.mine_size = setup.foe_size = 2;
  setup.seed = 5;
  PIF_EXPECT_EQ(s.begin(setup), true);
  Sprites sprites;
  static BattleScreen scr;
  scr.open(&s, &d, &sprites, &bag);
  Driver dr;
  dr.stack.push(&scr, dr.ui);
  bool both = false, sent = false;
  auto wait = [&](BattleScreen::Panel p) {
    const int limit = dr.frames + 4000;
    while (scr.panel() != p && dr.frames < limit) {
      dr.step();
      both = both || std::strstr(s.text(), "challenged by Lass Mimi and Lass Joy");
      sent = sent || std::strstr(s.text(), "Friend Bill sent out Cal");
    }
    PIF_EXPECT_EQ(scr.panel() == p, true);
  };
  wait(BattleScreen::Panel::Command);
  PIF_EXPECT_EQ(both, true);
  PIF_EXPECT_EQ(sent, true);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("What will Birdo do?"), true);
  PIF_EXPECT_EQ(dr.p.has("Ann") && dr.p.has("Bea") && dr.p.has("Cal"), true);  // an HP box each
  // On our side they stand left to right, on theirs right to left.
  PIF_EXPECT_EQ(s.view().visible[0] && s.view().visible[1] && s.view().visible[2] && s.view().visible[3], true);
  PIF_EXPECT_EQ(BattleScreen::target_rect(0, 2).x < BattleScreen::target_rect(2, 2).x, true);
  PIF_EXPECT_EQ(BattleScreen::target_rect(3, 2).x < BattleScreen::target_rect(1, 2).x, true);
  dr.tap(160, 60);
  wait(BattleScreen::Panel::Fight);
  dr.step();
  dr.tap(BattleScreen::move_rect(0).cx(), BattleScreen::move_rect(0).cy());
  wait(BattleScreen::Panel::Target);
  // The foe across comes first; the D-pad goes to the other one, and B goes back.
  dr.step();
  PIF_EXPECT_EQ(s.request().targets & 0b1010, 0b1010);
  PIF_EXPECT_EQ(dr.ui.focused(), BattleScreen::kTarget0 + 1);
  dr.step(Act::Left);
  PIF_EXPECT_EQ(dr.ui.focused(), BattleScreen::kTarget0 + 3);
  dr.step(Act::Cancel);
  wait(BattleScreen::Panel::Fight);
  dr.step();
  dr.step(Act::Confirm);
  wait(BattleScreen::Panel::Target);
  const int before = s.battle().battlers[3].hp;
  const Rect at = BattleScreen::target_rect(3, 2);
  dr.step();
  dr.tap(at.cx(), at.cy());
  // The partner needs no orders: on to the round.
  bool fainted = false;
  while (!fainted && dr.frames < 9000) {
    dr.step();
    fainted = s.battle().battlers[3].hp < before;
    PIF_EXPECT_EQ(scr.panel() == BattleScreen::Panel::Command, false);
  }
  PIF_EXPECT_EQ(fainted, true);
  while (!dr.stack.empty() && dr.frames < 60000) dr.step(dr.frames % 8 ? Act::None : Act::Confirm);
  PIF_EXPECT_EQ(dr.stack.empty(), true);
  PIF_EXPECT_EQ(s.decision(), 1);
  PIF_EXPECT_EQ(money, 170);  // both trainers pay: 8 x 10 + 9 x 10
}

// A pair of wild Pokémon: a ball goes for the one picked, and the battle goes on with the other.
PIF_TEST(battle_screen_ball_at_one_of_two_wild) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load_fixture(bytes, pack)) return;
  static mon::MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  mon::Rng rng;
  mon::Party party;
  mon::Pokemon a, b, wild[2];
  mon::create_pokemon(d, 2, 40, 1, rng, &a);
  mon::create_pokemon(d, 2, 40, 1, rng, &b);
  mon::Pokemon low;  // for its Tackle
  mon::create_pokemon(d, 2, 5, 1, rng, &low);
  a.moves[0] = b.moves[0] = low.moves[0], a.pp[0] = b.pp[0] = low.pp[0];
  mon::create_pokemon(d, 1, 2, 0, rng, &wild[0]);
  mon::create_pokemon(d, 1, 2, 0, rng, &wild[1]);
  wild[0].hp = wild[1].hp = 1;
  wild[1].shiny = mon::kShiny;
  b.shiny = mon::kShiny | mon::kShinyBody | mon::kShinyHead;
  std::snprintf(b.nickname, sizeof b.nickname, "Bibi");
  party.add(a);
  party.add(b);
  Bag bag;
  bag.party = &party;
  bag.balls = 90;
  static battle::BattleSession s;
  battle::BattleSetup setup;
  setup.data = &d;
  setup.peer = &bag;
  setup.party = party.mons;
  setup.party_count = party.count;
  setup.player_name = "Red";
  setup.foe = wild;
  setup.foe_count = 2;
  setup.mine_size = setup.foe_size = 2;
  setup.seed = 4;
  PIF_EXPECT_EQ(s.begin(setup), true);
  Sprites sprites;
  static BattleScreen scr;
  scr.open(&s, &d, &sprites, &bag);
  Driver dr;
  dr.stack.push(&scr, dr.ui);
  auto wait = [&](BattleScreen::Panel p) {
    const int limit = dr.frames + 4000;
    while (scr.panel() != p && dr.frames < limit) dr.step();
    PIF_EXPECT_EQ(scr.panel() == p, true);
  };
  wait(BattleScreen::Panel::Command);
  PIF_EXPECT_EQ(s.battle().battlers[1].name && s.battle().battlers[3].name, true);
  // An order for the first, then the second goes back to it; no ball from the second.
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Run"), true);
  // A star at the second wild one's box, two at the second of the player's.
  const ui::Rect theirs = BattleScreen::hp_rect(3, 2), ours = BattleScreen::hp_rect(2, 2);
  PIF_EXPECT_EQ(dr.p.stars.size(), 3u);
  // Top to bottom as they stand from the left: the foes' second stands left of their first.
  PIF_EXPECT_EQ(theirs.y < BattleScreen::hp_rect(1, 2).y, true);
  PIF_EXPECT_EQ(ours.y > BattleScreen::hp_rect(0, 2).y, true);
  PIF_EXPECT_EQ(BattleScreen::hp_rect(5, 3).y < BattleScreen::hp_rect(1, 3).y, true);
  for (const auto& star : dr.p.stars) {
    const ui::Rect& box = star.first > 190 ? ours : theirs;
    PIF_EXPECT_EQ(star.second >= box.y && star.second + 11 <= box.y + box.h, true);
  }
  dr.tap(160, 60);
  wait(BattleScreen::Panel::Fight);
  dr.step();
  dr.step(Act::Confirm);
  wait(BattleScreen::Panel::Target);
  dr.step();
  dr.step(Act::Confirm);
  wait(BattleScreen::Panel::Command);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("What will Bibi do?"), true);
  PIF_EXPECT_EQ(dr.p.has("Run") || dr.p.has("Ball x"), false);
  dr.step(Act::Cancel);
  wait(BattleScreen::Panel::Command);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("What will Birdo do?"), true);
  while (s.battle().caught_count == 0 && dr.frames < 60000) {
    if (scr.panel() == BattleScreen::Panel::Command && s.request().kind == battle::BattleSession::Req::Command) {
      dr.step(Act::Aux);
      wait(BattleScreen::Panel::Target);
      PIF_EXPECT_EQ(s.request().targets, 0b1010);
      dr.step();
      dr.step(Act::Left);
      dr.step(Act::Confirm);
    }
    dr.step();
  }
  PIF_EXPECT_EQ(s.battle().caught_count, 1);
  while (s.view().visible[3] && dr.frames < 60000) dr.step();
  PIF_EXPECT_EQ(s.view().visible[1], true);
  PIF_EXPECT_EQ(s.decision(), 0);
  // One is left: the next ball needs no picking, and ends it.
  while (!dr.stack.empty() && dr.frames < 90000) {
    PIF_EXPECT_EQ(scr.panel() == BattleScreen::Panel::Target, false);
    if (scr.panel() == BattleScreen::Panel::Command && s.request().kind == battle::BattleSession::Req::Command) dr.step(Act::Aux);
    else dr.step(scr.panel() == BattleScreen::Panel::Confirm ? Act::Cancel : Act::None);
  }
  PIF_EXPECT_EQ(s.decision(), 4);
  PIF_EXPECT_EQ(party.count, 4);
}

PIF_TEST(battle_screen_quick_throw_catches) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load_fixture(bytes, pack)) return;
  static mon::MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  mon::Rng rng;
  mon::Party party;
  mon::Pokemon me, wild;
  mon::create_pokemon(d, 2, 10, 1, rng, &me);
  mon::create_pokemon(d, 1, 2, 0, rng, &wild);
  party.add(me);
  Bag bag;
  bag.party = &party;
  bag.balls = 50;
  static battle::BattleSession s;
  battle::BattleSetup setup;
  setup.data = &d;
  setup.peer = &bag;
  setup.party = party.mons;
  setup.party_count = party.count;
  setup.player_name = "Red";
  setup.foe = &wild;
  setup.foe_count = 1;
  setup.seed = 4;
  PIF_EXPECT_EQ(s.begin(setup), true);
  Sprites sprites;
  static BattleScreen scr;
  scr.open(&s, &d, &sprites, &bag);
  Driver dr;
  dr.stack.push(&scr, dr.ui);
  int throws = 0;
  while (!dr.stack.empty() && dr.frames < 40000) {
    if (scr.panel() == BattleScreen::Panel::Command && s.request().kind == battle::BattleSession::Req::Command) {
      dr.step(Act::Aux);  // Y: quick throw
      ++throws;
    } else if (scr.panel() == BattleScreen::Panel::Confirm) {
      // The Pokémon is in the ball, which lies on the ground under it.
      dr.p.front = -1, dr.p.still = 0;
      scr.draw_top(dr.p);
      PIF_EXPECT_EQ(dr.p.front, -1);
      PIF_EXPECT_EQ(dr.p.still, symbol_hash("POKEBALL/thrown"));
      PIF_EXPECT_EQ(dr.p.still_x > 270 && dr.p.still_x < 320 && dr.p.still_y == 80, true);
      dr.step(Act::Confirm);  // Yes, a nickname: the keyboard comes up
      dr.step();
      PIF_EXPECT_EQ(dr.stack.size(), 2);
      PIF_EXPECT_EQ(dr.p.has("Leafo's nickname?"), true);
      dr.tap(screens::KeyboardScreen::key_rect(20).cx(), screens::KeyboardScreen::key_rect(20).cy());  // A
      dr.tap(screens::KeyboardScreen::key_rect(19).cx(), screens::KeyboardScreen::key_rect(19).cy());  // p
      dr.step(Act::Start);
      PIF_EXPECT_EQ(dr.stack.size(), 1);
    } else {
      dr.step();
    }
  }
  PIF_EXPECT_EQ(s.decision(), 4);
  PIF_EXPECT_EQ(party.count, 2);
  PIF_EXPECT_EQ(bag.balls, 50 - throws);
  PIF_EXPECT_EQ(std::strcmp(party.mons[1].nickname, "Ap"), 0);
}

PIF_TEST(thrown_ball_hits_the_pokemon_and_keeps_it) {
  using screens::BallThrow;
  BallThrow t;
  PIF_EXPECT_EQ(t.ball(), 0u);
  for (int shakes = 0; shakes <= 4; ++shakes) {
    t.start("GREATBALL"_h, shakes, false, {300, 60}, 96);
    PIF_EXPECT_EQ(t.caught(), shakes == 4);
    PIF_EXPECT_EQ(t.at(0).x < 0, true);
    int hit = 0, rocks = 0, drops = 0;
    bool gone = false;
    for (int f = 0; f <= t.frames(); ++f) {
      const BallThrow::Pose p = t.at(f);
      PIF_EXPECT_EQ(p.x <= 304 && p.y <= 150 && p.y >= 0, true);
      PIF_EXPECT_EQ(p.window >= 0 && p.window <= 96 && p.turn >= 0 && p.turn < 8, true);
      if (!hit && p.x == 300 && p.y == 60) hit = f;
      if (!hit) PIF_EXPECT_EQ(p.window, 96);  // nothing happens to the Pokémon before
      gone |= p.window == 0;
      const BallThrow::Sound s = t.sound(f);
      if (s.name && !std::strcmp(s.name, "se/battle ball shake")) ++rocks;
      if (s.name && !std::strcmp(s.name, "se/battle ball drop")) ++drops;
    }
    PIF_EXPECT_EQ(hit > 0 && gone, true);
    PIF_EXPECT_EQ(rocks, shakes < 3 ? shakes : 3);
    PIF_EXPECT_EQ(drops, 4);
    const BallThrow::Pose end = t.at(t.frames());
    PIF_EXPECT_EQ(end.ball, shakes == 4);
    PIF_EXPECT_EQ(end.window, shakes == 4 ? 0 : 96);
    if (shakes == 4) PIF_EXPECT_EQ(end.x == 300 && end.y == 96 && !end.open, true);
  }
  t.start("GREATBALL"_h, 4, true, {300, 60}, 96);
  const int critical = t.frames();
  t.start("GREATBALL"_h, 4, false, {300, 60}, 96);
  PIF_EXPECT_EQ(critical < t.frames(), true);  // one shake instead of three
}

namespace {
struct Dex : screens::DexSink {
  int owned_calls = 0;
  bool owned(uint32_t) override { return false; }
  void set_owned(uint32_t) override { ++owned_calls; }
};
}  // namespace

PIF_TEST(evolution_screen_evolves_or_stops_on_b) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load_fixture(bytes, pack)) return;
  static mon::MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  mon::Rng rng;
  for (int cancel = 0; cancel < 2; ++cancel) {
    mon::Pokemon leafo;
    mon::create_pokemon(d, 1, 7, 1, rng, &leafo);  // Leafo evolves into Rocko at 7
    const mon::EvolutionCheck c = mon::check_evolution_on_level_up(d, leafo, true);
    PIF_EXPECT_EQ(c.target, 3u);
    Sprites sprites;
    Dex dex;
    static screens::EvolutionScreen scr;
    PIF_EXPECT_EQ(scr.open(&d, &leafo, c, &sprites, &dex), true);
    Driver dr;
    dr.stack.push(&scr, dr.ui);
    bool said_evolving = false;
    while (!dr.stack.empty() && dr.frames < 3000) {
      const screens::EvolutionScreen::Req r = scr.request();
      if (r == screens::EvolutionScreen::Req::Evolving) {
        said_evolving = std::strcmp(scr.text(), "What? Leafo is evolving!") == 0;
        dr.step(cancel ? Act::Cancel : Act::None);
      } else {
        dr.step(r == screens::EvolutionScreen::Req::Message ? Act::Confirm : Act::None);
      }
    }
    PIF_EXPECT_EQ(dr.stack.empty(), true);
    PIF_EXPECT_EQ(said_evolving, true);
    PIF_EXPECT_EQ(scr.evolved(), cancel == 0);
    PIF_EXPECT_EQ(leafo.body, cancel ? 1 : 3);
    PIF_EXPECT_EQ(dex.owned_calls, cancel ? 0 : 1);
    if (!cancel) PIF_EXPECT_EQ(leafo.stats[mon::kDef] > 0, true);
  }
}

PIF_TEST(fusion_screen_fuses_and_unfuses_from_the_party) {
  using screens::FusionScreen;
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load_fixture(bytes, pack)) return;
  static mon::MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  static world::GameState gs;
  gs = world::GameState{};
  mon::Rng rng;
  mon::Pokemon leafo, birdo;
  mon::create_pokemon(d, 1, 9, 1, rng, &leafo);
  mon::create_pokemon(d, 2, 4, 1, rng, &birdo);
  gs.party.add(leafo);
  gs.party.add(birdo);
  Sprites sprites;
  static FusionScreen scr;
  PIF_EXPECT_EQ(FusionScreen::is_splicers(symbol_hash("DNASPLICERS")), true);
  PIF_EXPECT_EQ(FusionScreen::is_splicers(symbol_hash("POTION")), false);

  // Drives the screen: picks[] are the party cards to tap, choices[] the
  // Choice rows; every Confirm is Yes and every message is closed.
  auto run = [&](std::vector<int> picks, std::vector<int> choices, std::vector<std::string>* said) {
    PIF_EXPECT_EQ(scr.open(&d, &gs, symbol_hash("DNASPLICERS"), &sprites), true);
    Driver dr;
    dr.stack.push(&scr, dr.ui);
    size_t pi = 0, ci = 0;
    while (!dr.stack.empty() && dr.frames < 5000) {
      using R = FusionScreen::Req;
      const R r = scr.request();
      if (r == R::Message) {
        said->push_back(scr.text());
        dr.step(Act::Confirm);
      } else if (r == R::Pick && pi < picks.size()) {
        const int i = picks[pi++];
        dr.tap(8 + (i & 1) * 156 + 70, 28 + (i >> 1) * 56 + 26);
      } else if ((r == R::Choice || r == R::Preview) && ci < choices.size()) {
        const int i = choices[ci++];
        if (r == R::Preview) dr.tap(8 + i * 156 + 70, 90);
        else dr.tap(160, 40 + i * 52 + 22);
      } else if (r == R::Confirm) {
        dr.tap(80, 120);
      } else if (r == R::Forget) {
        dr.step(Act::Cancel);
      } else {
        dr.step();
      }
    }
    PIF_EXPECT_EQ(dr.stack.empty(), true);
  };
  auto has = [](const std::vector<std::string>& v, const char* s) {
    for (const auto& t : v)
      if (t.find(s) != std::string::npos) return true;
    return false;
  };

  // Itself: refused.
  std::vector<std::string> said;
  run({0, 0}, {}, &said);
  PIF_EXPECT_EQ(has(said, "Leafo can't be fused with itself!"), true);
  PIF_EXPECT_EQ(gs.party.count, 2);

  // Leafo as the body, Birdo as the head; the head's ability, the body's
  // nature, combined moves.
  said.clear();
  run({0, 1}, {0, 1, 0, 0}, &said);
  PIF_EXPECT_EQ(gs.party.count, 1);
  const mon::Pokemon& f = gs.party.mons[0];
  PIF_EXPECT_EQ(f.body, 1);
  PIF_EXPECT_EQ(f.head, 2);
  PIF_EXPECT_EQ(f.level, (2 * 9 + 4) / 3);
  PIF_EXPECT_EQ(f.nature, leafo.nature);
  PIF_EXPECT_EQ(f.ability, d.ability_by_hash(symbol_hash("KEENEYE")));
  bool knows = false;
  for (int i = 0; i < mon::kMaxMoves; ++i) knows |= f.moves[i] == birdo.moves[0];
  PIF_EXPECT_EQ(knows, true);
  PIF_EXPECT_EQ(gs.variable(126), 1);
  PIF_EXPECT_EQ(gs.dex_owned(1u * d.nb_pokemon() + 2), true);
  PIF_EXPECT_EQ(has(said, "were fused into"), true);

  // Unfusing gives back both halves at the EXP they had.
  said.clear();
  run({0}, {}, &said);
  PIF_EXPECT_EQ(has(said, "successfully unfused"), true);
  PIF_EXPECT_EQ(gs.party.count, 2);
  PIF_EXPECT_EQ(gs.party.mons[0].body, 1);
  PIF_EXPECT_EQ(gs.party.mons[0].head, 0);
  PIF_EXPECT_EQ(gs.party.mons[0].level, 9);
  PIF_EXPECT_EQ(gs.party.mons[1].body, 2);
  PIF_EXPECT_EQ(gs.party.mons[1].level, 4);
}
