// The M7 menus (party, bag, keyboard, save card, title, dock) driven with
// taps and buttons through a recording painter, as the battle screen tests do.
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core/symbol.h"
#include "mon/medicine.h"
#include "fixture_files.h"
#include "screens/bag.h"
#include "screens/character.h"
#include "screens/dock.h"
#include "screens/keyboard.h"
#include "screens/mart.h"
#include "screens/options.h"
#include "screens/start_menu.h"
#include "screens/trainer_card.h"
#include "ui/theme.h"
#include "world/options.h"
#include "world/mart.h"
#include "screens/party.h"
#include "screens/pc.h"
#include "screens/ready_menu.h"
#include "screens/pokedex.h"
#include "screens/hall_of_fame.h"
#include "screens/launch.h"
#include "screens/save_menu.h"
#include "screens/storage.h"
#include "screens/evolution.h"
#include "screens/fusion.h"
#include "mon/item_effects.h"
#include "screens/summary.h"
#include "screens/trade.h"
#include "layout_check.h"
#include "test.h"
#include "ui/touch.h"

using namespace pif;
using namespace pif::ui;

namespace {
class TextPainter : public Painter {
 public:
  void rect(float, float, float, float, uint32_t, float) override {}
  void text(float, float, const char* s, float, uint32_t, Align, float) override {
    if (texts.size() < 512) texts.emplace_back(s);
  }
  float text_width(const char* s, float scale) override { return std::strlen(s) * 12.0f * scale; }
  void battler(int, float, float, float, bool, float) override {}
  bool has(const char* s) const {
    for (const auto& t : texts)
      if (t.find(s) != std::string::npos) return true;
    return false;
  }
  std::vector<std::string> texts;
};

struct Driver {
  TextPainter p;
  Ui ui;
  TouchTracker tt;
  BottomStack stack;
  void step(Act a = Act::None) {
    InputFrame f;
    f.act = a;
    f.touch = tt.touch();
    p.texts.clear();
    ui.begin(f, p);
    stack.update(ui);
    ui.end();
    if (Screen* s = stack.top()) s->draw_top(p);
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
  void tap(Rect r) { tap(r.cx(), r.cy()); }
};

bool load(std::vector<uint8_t>& bytes, PackView& pack) {
  const char* dir = std::getenv("PIF_FIXTURE_DIR");
  if (!dir) return false;
  char path[512];
  std::snprintf(path, sizeof path, "%s/data.pak", dir);
  return fixture::read_all(path, bytes) && pack.open(bytes.data(), bytes.size(), PackKind::Data) == PackError::None;
}

class Sink : public screens::SaveSink {
 public:
  bool ok = true;
  int calls = 0;
  bool save_game() override {
    ++calls;
    return ok;
  }
};
}  // namespace

PIF_TEST(party_screen_switches_and_opens_summary) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static mon::MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  mon::Rng rng;
  mon::Party party;
  mon::Pokemon a, b;
  mon::create_pokemon(d, 1, 5, 1, rng, &a);
  mon::create_pokemon(d, 2, 7, 1, rng, &b);
  party.add(a);
  party.add(b);
  static screens::SummaryScreen summary;
  static screens::PartyScreen scr;
  scr.open(&d, &party, nullptr, &summary, "Red", 1);
  Driver dr;
  dr.stack.push(&scr, dr.ui);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Leafo"), true);
  // Tap card 0: the sheet; Switch; tap card 1: swapped.
  dr.tap(screens::PartyScreen::card_rect(0));
  PIF_EXPECT_EQ(scr.sheet_open(), true);
  dr.tap(120, 222);  // Switch
  PIF_EXPECT_EQ(scr.moving(), 0);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Move to where?"), true);
  dr.tap(screens::PartyScreen::card_rect(1));
  PIF_EXPECT_EQ(party.mons[0].body, 2);
  PIF_EXPECT_EQ(party.mons[1].body, 1);
  // Nickname from the action sheet; the species' own name clears it again.
  for (const char* want : {"A", ""}) {
    dr.tap(screens::PartyScreen::card_rect(0));
    dr.tap(200, 222);
    PIF_EXPECT_EQ(dr.stack.size(), 2);
    if (want[0]) dr.tap(screens::KeyboardScreen::key_rect(20));
    else dr.step(Act::Cancel);  // Del
    dr.step(Act::Start);
    dr.step();
    PIF_EXPECT_EQ(dr.stack.size(), 1);
    PIF_EXPECT_EQ(std::strcmp(party.mons[0].nickname, want), 0);
  }
  // Buttons: A on the focused card, A on Summary pushes the summary.
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(scr.sheet_open(), true);
  dr.step();
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(dr.stack.size(), 2);
  PIF_EXPECT_EQ(dr.stack.top() == &summary, true);
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(dr.stack.size(), 1);
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(dr.stack.empty(), true);
}

// Change moves: offered once a move was forgotten, and what it forgot comes back.
PIF_TEST(party_changes_to_forgotten_moves) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static mon::MonData d;
  d.load(pack);
  mon::Rng rng;
  mon::Pokemon a;
  mon::create_pokemon(d, 1, 9, 1, rng, &a);
  const uint16_t first = a.moves[0];
  uint16_t other = mon::kNone16;
  for (uint16_t m = 0; m < d.move_total() && other == mon::kNone16; ++m)
    if (mon::can_teach(d, a, m) == mon::TeachCheck::Ok) other = m;
  if (first == mon::kNone16 || other == mon::kNone16) return;
  static mon::Party party;
  party = mon::Party{};
  party.add(a);
  static screens::PartyScreen scr;
  scr.open(&d, &party, nullptr, nullptr, "Red", 1);
  Driver dr;
  dr.stack.push(&scr, dr.ui);
  dr.tap(screens::PartyScreen::card_rect(0));
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Change moves"), false);
  dr.step(Act::Cancel);
  mon::teach_move(d, &party.mons[0], other, 0);
  PIF_EXPECT_EQ(static_cast<int>(party.mons[0].learned_n), 1);
  dr.tap(screens::PartyScreen::card_rect(0));
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Change moves"), true);
  dr.tap(screens::PartyScreen::change_rect(0, 1));
  PIF_EXPECT_EQ(dr.stack.size(), 2);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Remember which move?"), true);
  dr.step(Act::Confirm);  // the only move
  dr.step();
  dr.step(Act::Confirm);  // Yes, or the first of four
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("learned"), true);
  bool knows = false;
  for (uint16_t m : party.mons[0].moves) knows |= m == first;
  PIF_EXPECT_EQ(knows, true);
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(dr.stack.size(), 1);
}

PIF_TEST(registered_items_and_moves_in_the_ready_menu) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static mon::MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  static world::ScriptData sd;
  PIF_EXPECT_EQ(sd.load(pack), true);
  static world::GameState gs;
  mon::Rng rng;
  mon::Pokemon a;
  mon::create_pokemon(d, 2, 9, 1, rng, &a);
  gs.party.add(a);
  static screens::PartyScreen party;
  static screens::ReadyMenuScreen ready;
  party.set_state(&gs);
  party.open(&d, &gs.party, nullptr, nullptr, "", 0);
  PIF_EXPECT_EQ(ready.open(&gs, &sd, &d, &party), false);  // nothing yet
  gs.add_item(symbol_hash("REPEL"), 2);
  static screens::BagScreen bag;
  bag.open(&gs, &sd, &d, &party, nullptr);
  Driver dr;
  dr.stack.push(&bag, dr.ui);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Register"), true);
  dr.tap(screens::BagScreen::button_rect_of_six(4));
  PIF_EXPECT_EQ(gs.is_registered(symbol_hash("REPEL")), true);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Deselect"), true);
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(dr.stack.empty(), true);
  PIF_EXPECT_EQ(ready.open(&gs, &sd, &d, &party), true);
  dr.stack.push(&ready, dr.ui);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("x2"), true);
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(dr.stack.empty(), true);
  PIF_EXPECT_EQ(ready.picked() == symbol_hash("REPEL") && ready.slot() == -1, true);
  bag.open(&gs, &sd, &d, &party, nullptr);
  bag.use_item(ready.picked());
  dr.stack.push(&bag, dr.ui);
  dr.step();
  dr.step();
  PIF_EXPECT_EQ(gs.repel, 100);
  dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(dr.stack.empty(), true);  // back on the map, not in the Bag
}

PIF_TEST(bag_uses_a_potion_on_the_chosen_pokemon) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static mon::MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  static world::ScriptData sd;
  PIF_EXPECT_EQ(sd.load(pack), true);
  world::ScriptData::ItemInfo info;
  PIF_EXPECT_EQ(sd.item_info(symbol_hash("POTION"), &info), true);
  PIF_EXPECT_EQ(info.price, 300u);
  PIF_EXPECT_EQ(std::strcmp(info.description, "Restores 20 HP."), 0);
  static world::GameState gs;
  mon::Rng rng;
  mon::Pokemon a;
  mon::create_pokemon(d, 2, 9, 1, rng, &a);
  a.hp = 1;
  gs.party.add(a);
  gs.add_item(symbol_hash("POTION"), 2);
  static screens::PartyScreen party;
  static screens::BagScreen bag;
  bag.open(&gs, &sd, &d, &party, nullptr);
  PIF_EXPECT_EQ(bag.pocket(), 2);  // opens on the first pocket with items: Medicine
  Driver dr;
  dr.stack.push(&bag, dr.ui);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Potion"), true);
  PIF_EXPECT_EQ(dr.p.has("x2"), true);
  PIF_EXPECT_EQ(dr.p.has("Restores 20 HP."), true);  // top screen
  dr.tap(260, 222);  // Use
  PIF_EXPECT_EQ(dr.stack.top() == &party, true);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Use on which"), true);
  dr.tap(screens::PartyScreen::card_rect(0));
  PIF_EXPECT_EQ(dr.stack.top() == &bag, true);
  dr.step();
  const int healed = gs.party.mons[0].stats[mon::kHp] > 21 ? 21 : gs.party.mons[0].stats[mon::kHp];
  PIF_EXPECT_EQ(gs.party.mons[0].hp, healed);
  PIF_EXPECT_EQ(gs.item_quantity(symbol_hash("POTION")), 1);
  PIF_EXPECT_EQ(dr.p.has("HP was restored by"), true);
  dr.step(Act::Confirm);  // closes the message
  // At full HP a second Potion has no effect and is kept.
  gs.party.mons[0].hp = gs.party.mons[0].stats[mon::kHp];
  dr.step(Act::Confirm);  // A on the selected row = Use
  PIF_EXPECT_EQ(dr.stack.top() == &party, true);
  dr.tap(screens::PartyScreen::card_rect(0));
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("It won't have any effect."), true);
  PIF_EXPECT_EQ(gs.item_quantity(symbol_hash("POTION")), 1);
  dr.step(Act::Cancel);
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(dr.stack.empty(), true);
}

PIF_TEST(bag_sorts_a_pocket_and_tosses) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static mon::MonData d;
  d.load(pack);
  static world::ScriptData sd;
  sd.load(pack);
  static world::GameState gs;
  gs = world::GameState{};
  const uint32_t oran = symbol_hash("ORANBERRY"), left = symbol_hash("LEFTOVERS"), ball = symbol_hash("POKEBALL");
  gs.add_item(oran, 5);
  gs.add_item(ball, 2);
  gs.add_item(left, 9);
  static screens::PartyScreen party;
  static screens::BagScreen bag;
  bag.open(&gs, &sd, &d, &party, nullptr);
  PIF_EXPECT_EQ(bag.shown(), 2);
  Driver dr;
  dr.stack.push(&bag, dr.ui);
  dr.step();
  auto sort = [&](int downs) {
    dr.tap(screens::BagScreen::button_rect(1));
    dr.step();
    PIF_EXPECT_EQ(dr.p.has("How to sort?"), true);
    for (int i = 0; i < downs; ++i) dr.step(Act::Down);
    dr.step(Act::Confirm);
    dr.step();
  };
  sort(0);  // by name
  PIF_EXPECT_EQ(bag.selected_item(), left);
  PIF_EXPECT_EQ(gs.item_quantity(left), 9);
  PIF_EXPECT_EQ(gs.item_quantity(oran), 5);
  PIF_EXPECT_EQ(gs.item_quantity(ball), 2);
  sort(0);  // again: the other way round
  PIF_EXPECT_EQ(bag.selected_item(), oran);
  sort(1);  // by quantity
  PIF_EXPECT_EQ(bag.selected_item(), oran);
  sort(1);
  PIF_EXPECT_EQ(bag.selected_item(), left);
  // Toss 3 of the 9: Up twice, then Toss and Yes.
  dr.tap(screens::BagScreen::button_rect(3));
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Toss out how many?"), true);
  dr.step(Act::Up);
  dr.step(Act::Up);
  dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Is it OK to throw away"), true);
  dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Threw away 3"), true);
  PIF_EXPECT_EQ(gs.item_quantity(left), 6);
  dr.tap(screens::MessageOverlay::ok_rect());
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Threw away 3"), false);
}

PIF_TEST(a_trade_plays_through) {
  using T = screens::TradeScreen;
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static mon::MonData d;
  d.load(pack);
  mon::Rng rng;
  static mon::Pokemon mine, theirs;
  mon::create_pokemon(d, 1, 9, 77, rng, &mine);
  mon::create_pokemon(d, 2, 9, 5, rng, &theirs);
  std::snprintf(theirs.nickname, sizeof theirs.nickname, "Pidge");
  static std::vector<T::Sound> sounds;
  sounds.clear();
  static T scr;
  scr.open(&d, &mine, &theirs, "Red", 77, "Mimi", nullptr, [](T::Sound s, void*) { sounds.push_back(s); }, nullptr);
  Driver dr;
  dr.stack.push(&scr, dr.ui);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("ID: 00077   OT: Red"), true);
  dr.tap(160, 120);
  PIF_EXPECT_EQ(scr.step() == T::Step::Send, true);
  for (int i = 0; i < T::kSendFrames; ++i) dr.step(Act::Confirm);  // buttons don't skip it
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("For Red's Leafo,"), true);
  PIF_EXPECT_EQ(dr.p.has("Mimi sends Pidge."), true);
  dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Mimi bids farewell to Pidge."), true);
  dr.step(Act::Confirm);
  for (int i = 0; i < T::kReceiveFrames; ++i) dr.step();
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("NN: Pidge   OT: Mimi"), true);
  dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Take good care of Pidge."), true);
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(dr.stack.empty(), true);
  const std::vector<T::Sound> want = {T::Sound::Start, T::Sound::Recall, T::Sound::Absorb, T::Sound::Drop, T::Sound::Drop,
                                      T::Sound::Drop, T::Sound::Drop, T::Sound::Recall, T::Sound::Cry, T::Sound::End};
  PIF_EXPECT_EQ(sounds == want, true);
  // The picture is whole at the start and the end, and gone in between.
  PIF_EXPECT_EQ(T::sending(0).window, 96);
  PIF_EXPECT_EQ(T::sending(T::kSendFrames - 1).window, 0);
  PIF_EXPECT_EQ(T::receiving(0).window, 0);
  PIF_EXPECT_EQ(T::receiving(T::kReceiveFrames - 1).window, 96);
}

PIF_TEST(quest_log_lists_quests_and_shows_who_gave_them) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static world::ScriptData sd;
  sd.load(pack);
  world::ScriptData::QuestInfo info;
  PIF_EXPECT_EQ(sd.quest_info(symbol_hash("pewter_1"), &info), true);
  PIF_EXPECT_EQ(std::strcmp(info.place, "Pewter City"), 0);
  PIF_EXPECT_EQ(info.picture, symbol_hash("quest/npc"));
  PIF_EXPECT_EQ(static_cast<int>(info.frame_w), 8);  // 64 x 96, half size
  PIF_EXPECT_EQ(static_cast<int>(info.frame_h), 12);
  PIF_EXPECT_EQ(sd.quest_info(symbol_hash("0"), &info), true);  // its sheet is missing
  PIF_EXPECT_EQ(info.picture, 0u);
  PIF_EXPECT_EQ(static_cast<int>(info.kind), static_cast<int>(world::ScriptData::kRocketQuest));
  static world::GameState gs;
  gs = world::GameState{};
  gs.quests[0] = {symbol_hash("pewter_1"), false};
  gs.quests[1] = {symbol_hash("0"), true};
  gs.quest_count = 2;
  gs.add_item(symbol_hash("NOTEBOOK"), 1);
  static screens::PartyScreen party;
  static screens::BagScreen bag;
  static screens::QuestLogScreen log;
  bag.open(&gs, &sd, nullptr, &party, nullptr);
  bag.set_quest_log(&log);
  Driver dr;
  dr.stack.push(&bag, dr.ui);
  dr.step();
  dr.tap(screens::BagScreen::button_rect(4));
  PIF_EXPECT_EQ(dr.stack.top() == &log, true);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Side Quests: 1"), true);
  PIF_EXPECT_EQ(dr.p.has("Nectar garden"), true);
  PIF_EXPECT_EQ(dr.p.has("Bring \"Honey\" to the lady."), true);
  PIF_EXPECT_EQ(dr.p.has("Not completed"), true);
  dr.step(Act::NextPage);
  dr.step();
  PIF_EXPECT_EQ(log.completed(), true);
  PIF_EXPECT_EQ(dr.p.has("Steal it"), true);
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(dr.stack.top() == &bag, true);
}

// Give in the Bag, the switch question, and Take in the party.
PIF_TEST(held_items_give_switch_and_take) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static mon::MonData d;
  d.load(pack);
  static world::ScriptData sd;
  sd.load(pack);
  static world::GameState gs;
  gs = world::GameState{};
  mon::Rng rng;
  mon::Pokemon a;
  mon::create_pokemon(d, 2, 9, 1, rng, &a);
  gs.party.add(a);
  const uint32_t potion = symbol_hash("POTION");
  gs.add_item(potion, 2);
  static screens::PartyScreen party;
  static screens::BagScreen bag;
  bag.open(&gs, &sd, &d, &party, nullptr);
  Driver dr;
  dr.stack.push(&bag, dr.ui);
  dr.step();
  dr.step(Act::Down);  // past the last item to the buttons: Give
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(dr.stack.top() == &party, true);
  dr.tap(screens::PartyScreen::card_rect(0));
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("is now holding the"), true);
  PIF_EXPECT_EQ(gs.party.mons[0].item, d.item_number(potion));
  PIF_EXPECT_EQ(gs.item_quantity(potion), 1);
  dr.step(Act::Confirm);
  dr.tap(160, 222);
  dr.tap(screens::PartyScreen::card_rect(0));
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("is already holding a"), true);
  dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("switch the two items?"), true);
  dr.step(Act::Confirm);  // Yes
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Took the"), true);
  PIF_EXPECT_EQ(gs.item_quantity(potion), 1);
  dr.step(Act::Confirm);
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(dr.stack.empty(), true);
  static screens::SummaryScreen summary;
  party.set_state(&gs);
  party.open(&d, &gs.party, nullptr, &summary, "Red", 1);
  dr.stack.push(&party, dr.ui);
  dr.tap(screens::PartyScreen::card_rect(0));
  dr.tap(196, 222);  // Take
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Received the"), true);
  PIF_EXPECT_EQ(gs.party.mons[0].item, 0);
  PIF_EXPECT_EQ(gs.item_quantity(potion), 2);
}

PIF_TEST(medicine_for_stats_and_happiness) {
  mon::Pokemon p;
  p.body = 1;
  p.happiness = 70;
  p.stats[mon::kHp] = 40;
  p.hp = 10;
  p.status = mon::Status::Poison;
  char msg[128];
  // Herbs heal more and are resented.
  PIF_EXPECT_EQ(int(mon::use_medicine(symbol_hash("HEALPOWDER"), &p, "Leafo", msg, sizeof msg)), int(mon::UseResult::Used));
  PIF_EXPECT_EQ(int(p.status), int(mon::Status::None));
  PIF_EXPECT_EQ(p.happiness, 65);
  PIF_EXPECT_EQ(mon::medicine_move_prompt(symbol_hash("ETHER")) != nullptr, true);
  PIF_EXPECT_EQ(mon::medicine_move_prompt(symbol_hash("ELIXIR")) == nullptr, true);
  PIF_EXPECT_EQ(mon::is_medicine(symbol_hash("HPUP")), true);
}

PIF_TEST(medicine_matches_upstream_handlers) {
  mon::Pokemon p;
  p.body = 1;
  p.stats[mon::kHp] = 40;
  p.hp = 0;
  char msg[96];
  PIF_EXPECT_EQ(int(mon::use_medicine(symbol_hash("POTION"), &p, "Leafo", msg, sizeof msg)), int(mon::UseResult::NoEffect));
  PIF_EXPECT_EQ(int(mon::use_medicine(symbol_hash("REVIVE"), &p, "Leafo", msg, sizeof msg)), int(mon::UseResult::Used));
  PIF_EXPECT_EQ(p.hp, 20);
  p.status = mon::Status::Poison;
  PIF_EXPECT_EQ(int(mon::use_medicine(symbol_hash("BURNHEAL"), &p, "Leafo", msg, sizeof msg)), int(mon::UseResult::NoEffect));
  PIF_EXPECT_EQ(int(mon::use_medicine(symbol_hash("ANTIDOTE"), &p, "Leafo", msg, sizeof msg)), int(mon::UseResult::Used));
  PIF_EXPECT_EQ(std::strcmp(msg, "Leafo was cured of its poisoning."), 0);
  PIF_EXPECT_EQ(int(mon::use_medicine(symbol_hash("SUPERPOTION"), &p, "Leafo", msg, sizeof msg)), int(mon::UseResult::Used));
  PIF_EXPECT_EQ(std::strcmp(msg, "Leafo's HP was restored by 20 points."), 0);
  PIF_EXPECT_EQ(int(mon::use_medicine(symbol_hash("FULLRESTORE"), &p, "Leafo", msg, sizeof msg)), int(mon::UseResult::NoEffect));
  PIF_EXPECT_EQ(int(mon::use_medicine(symbol_hash("POKEBALL"), &p, "Leafo", msg, sizeof msg)), int(mon::UseResult::NotHandled));
}

PIF_TEST(keyboard_types_deletes_and_falls_back) {
  static screens::KeyboardScreen kb;
  kb.open("Your name?", "", 1, 5, "Red");
  Driver dr;
  dr.stack.push(&kb, dr.ui);
  dr.step();
  dr.tap(screens::KeyboardScreen::key_rect(10 + 1));  // 'W' (shift on for the first letter)
  dr.tap(screens::KeyboardScreen::key_rect(20 + 0));  // 'a'
  PIF_EXPECT_EQ(std::strcmp(kb.text(), "Wa"), 0);
  dr.step(Act::Cancel);  // B deletes
  PIF_EXPECT_EQ(std::strcmp(kb.text(), "W"), 0);
  for (int i = 0; i < 8; ++i) dr.tap(screens::KeyboardScreen::key_rect(0));
  PIF_EXPECT_EQ(std::strcmp(kb.text(), "W1111"), 0);  // max length 5
  dr.step(Act::Start);
  PIF_EXPECT_EQ(kb.finished(), true);
  PIF_EXPECT_EQ(dr.stack.empty(), true);
  // Empty entry: OK gives the default name.
  kb.open("Your name?", "", 1, 7, "Red");
  dr.stack.push(&kb, dr.ui);
  dr.step();
  dr.tap(283, 215);  // OK
  PIF_EXPECT_EQ(kb.finished(), true);
  PIF_EXPECT_EQ(std::strcmp(kb.text(), "Red"), 0);
}

PIF_TEST(character_screen_names_and_picks_gender) {
  using C = screens::CharacterScreen;
  static C scr;
  static world::GameState gs;
  gs = world::GameState();
  scr.open(&gs, false, false);
  Driver dr;
  dr.stack.push(&scr, dr.ui);
  dr.step();
  PIF_EXPECT_EQ(std::strcmp(scr.name(), "Red"), 0);
  dr.tap(C::gender_rect(true));
  PIF_EXPECT_EQ(scr.female(), true);
  PIF_EXPECT_EQ(std::strcmp(scr.name(), "Green"), 0);
  dr.tap(C::name_rect());
  PIF_EXPECT_EQ(dr.stack.size(), 2);
  dr.step(Act::Start);  // left empty: still the default, whatever the gender
  dr.step();
  PIF_EXPECT_EQ(dr.stack.size(), 1);
  dr.tap(C::gender_rect(false));
  PIF_EXPECT_EQ(std::strcmp(scr.name(), "Red"), 0);
  dr.tap(C::name_rect());
  dr.tap(screens::KeyboardScreen::key_rect(20));
  dr.step(Act::Start);
  dr.step();
  PIF_EXPECT_EQ(std::strcmp(scr.name(), "A"), 0);
  dr.step(Act::Start);  // Confirm
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Is this information correct?"), true);
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(dr.stack.size(), 1);
  dr.step(Act::Start);
  dr.step(Act::Confirm);  // Yes: then the mode
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Expert"), true);
  PIF_EXPECT_EQ(dr.p.has("Legendary"), false);  // no League won yet
  dr.tap(C::mode_rect(1));  // Remix, then the difficulty, Normal by default
  dr.step();
  PIF_EXPECT_EQ(gs.switch_on(world::kSwRemix), true);
  PIF_EXPECT_EQ(scr.on_difficulty(), true);
  PIF_EXPECT_EQ(scr.difficulty(), 1);
  dr.step(Act::Cancel);  // B: back to the mode, and to who the player is
  dr.step();
  PIF_EXPECT_EQ(scr.on_difficulty(), false);
  dr.step(Act::Cancel);
  dr.step();
  PIF_EXPECT_EQ(scr.on_question(), false);
  PIF_EXPECT_EQ(dr.stack.size(), 1);
  dr.step(Act::Start);
  dr.step(Act::Confirm);
  dr.step();
  dr.tap(C::mode_rect(0));
  dr.step();
  PIF_EXPECT_EQ(gs.switch_on(world::kSwRemix), false);
  dr.tap(C::difficulty_rect(2));
  dr.step();
  PIF_EXPECT_EQ(dr.stack.empty(), true);
  PIF_EXPECT_EQ(scr.cancelled(), false);
  PIF_EXPECT_EQ(scr.difficulty(), 2);
  scr.open(&gs, false, false);
  dr.stack.push(&scr, dr.ui);
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(scr.cancelled(), true);
  // With the D-pad alone: Name, Gender, Hair, Confirm, one row at a time.
  scr.open(&gs, false, false);
  dr.stack.push(&scr, dr.ui);
  dr.step();
  dr.step(Act::Down);
  dr.step(Act::Right);
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(scr.female(), true);
  const int hair = scr.look(true).hair_version;
  dr.step(Act::Down);
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(scr.look(true).hair_version, hair % 4 + 1);
  dr.step(Act::Down);
  dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Is this information correct?"), true);
}

PIF_TEST(new_game_modes_and_randomizer_settings) {
  using C = screens::CharacterScreen;
  using R = screens::RandomizerScreen;
  static C scr;
  static world::GameState gs;
  gs = world::GameState();
  Driver dr;
  auto to_mode = [&](bool saves, bool legendary) {
    gs = world::GameState();
    scr.open(&gs, saves, legendary);
    dr.stack.push(&scr, dr.ui);
    dr.step();
    dr.step(Act::Start);
    dr.step(Act::Confirm);
    dr.step();
  };
  to_mode(true, false);
  dr.tap(C::mode_rect(3));  // Randomized: its settings
  dr.step();
  PIF_EXPECT_EQ(dr.stack.size(), 2);
  PIF_EXPECT_EQ(gs.switch_on(world::kSwWild) && gs.switch_on(world::kSwWildGlobal), true);
  dr.tap(R::row_rect(1));  // Global to Area
  PIF_EXPECT_EQ(gs.switch_on(world::kSwWildArea), true);
  PIF_EXPECT_EQ(gs.switch_on(world::kSwWildGlobal), false);
  dr.tap(R::row_rect(2));  // the range: 25 to 50
  PIF_EXPECT_EQ(int(gs.variable(world::kVarWildRange)), 50);
  dr.step(Act::NextPage);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Static encounters"), true);
  dr.tap(R::row_rect(0));  // starters: first stage to any to off
  PIF_EXPECT_EQ(gs.switch_on(world::kSwStarters), true);
  PIF_EXPECT_EQ(gs.switch_on(world::kSwStartersFirstStage), false);
  dr.tap(R::row_rect(0));
  PIF_EXPECT_EQ(gs.switch_on(world::kSwStarters), false);
  dr.step(Act::Cancel);  // back to the mode, and in again: the settings are kept
  dr.step();
  dr.step();
  PIF_EXPECT_EQ(dr.stack.size(), 1);
  PIF_EXPECT_EQ(dr.p.has("Remix"), true);
  dr.tap(C::mode_rect(3));
  dr.step();
  PIF_EXPECT_EQ(int(gs.variable(world::kVarWildRange)), 50);
  dr.step(Act::Start);
  dr.step();
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Hoenn"), true);  // fixed starters and another save: which ones
  dr.tap(C::starter_rect(2));
  PIF_EXPECT_EQ(gs.switch_on(world::kSwHoennStarters), true);
  dr.step();
  PIF_EXPECT_EQ(scr.on_difficulty(), true);
  dr.tap(C::difficulty_rect(1));
  PIF_EXPECT_EQ(dr.stack.empty(), true);
  PIF_EXPECT_EQ(int(world::game_mode(gs)), int(world::GameMode::Randomized));
  to_mode(true, true);  // the League was won once
  PIF_EXPECT_EQ(dr.p.has("Legendary"), true);
  dr.tap(C::mode_rect(4));
  dr.step();
  PIF_EXPECT_EQ(scr.on_difficulty(), true);
  PIF_EXPECT_EQ(int(world::game_mode(gs)), int(world::GameMode::Legendary));
}

PIF_TEST(save_card_and_title_screen) {
  static world::GameState gs;
  std::strcpy(gs.player_name, "Alex");
  gs.badges = 1;
  gs.play_seconds = 3 * 3600 + 25 * 60;
  Sink sink;
  static screens::SaveScreen save;
  save.open(screens::SaveSummary::of(gs, "Pallet Town"), &sink, false);
  Driver dr;
  dr.stack.push(&save, dr.ui);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Pallet Town"), true);
  PIF_EXPECT_EQ(dr.p.has("3:25"), true);
  PIF_EXPECT_EQ(dr.p.has("Alex"), true);
  dr.tap(264, 222);  // Save
  PIF_EXPECT_EQ(sink.calls, 1);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Alex saved the game."), true);
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(dr.stack.empty(), true);
  sink.ok = false;
  save.open(screens::SaveSummary::of(gs, "Pallet Town"), &sink, true);
  dr.stack.push(&save, dr.ui);
  dr.step(Act::Confirm);  // A on the focused Save button
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Save failed."), true);
}

PIF_TEST(dock_reports_actions_and_dims_during_events) {
  mon::Party party;
  mon::Pokemon a;
  a.body = 1;
  a.level = 5;
  a.stats[mon::kHp] = a.hp = 20;
  party.add(a);
  screens::DockPanel dock;
  screens::DockInfo info;
  info.map_name = "Pallet Town";
  info.party = &party;
  Driver dr;
  auto run = [&](Act act) {
    InputFrame f;
    f.act = act;
    f.touch = dr.tt.touch();
    dr.p.texts.clear();
    dr.ui.begin(f, dr.p);
    const screens::DockPanel::Action r = dock.update(dr.ui, info, nullptr, nullptr);
    dr.ui.end();
    if (dr.tt.touch().released) dr.tt.feed(false, 0, 0);
    return r;
  };
  auto tap = [&](Rect r) {
    dr.tt.feed(true, r.cx(), r.cy());
    run(Act::None);
    dr.tt.feed(true, r.cx(), r.cy());
    run(Act::None);
    dr.tt.feed(false, 0, 0);
    return run(Act::None);
  };
  run(Act::None);
  PIF_EXPECT_EQ(dr.p.has("Pallet Town"), true);
  PIF_EXPECT_EQ(int(tap(screens::DockPanel::dock_rect(1)).kind), int(screens::DockPanel::Kind::Bag));
  PIF_EXPECT_EQ(int(tap(screens::DockPanel::dock_rect(2)).kind), int(screens::DockPanel::Kind::Save));
  const screens::DockPanel::Action s = tap(screens::DockPanel::member_rect(0));
  PIF_EXPECT_EQ(int(s.kind), int(screens::DockPanel::Kind::Summary));
  PIF_EXPECT_EQ(s.index, 0);
  info.enabled = false;
  PIF_EXPECT_EQ(int(tap(screens::DockPanel::dock_rect(0)).kind), int(screens::DockPanel::Kind::None));
  info.enabled = true;
  info.focused = true;
  PIF_EXPECT_EQ(int(run(Act::Cancel).kind), int(screens::DockPanel::Kind::Leave));
}

PIF_TEST(mart_uses_the_prices_a_clerk_sets) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static world::ScriptData sd;
  PIF_EXPECT_EQ(sd.load(pack), true);
  static world::GameState gs;
  gs = world::GameState{};
  gs.money = 1000;
  const uint32_t ball = symbol_hash("POKEBALL"), potion = symbol_hash("POTION");
  gs.mart_prices[0] = {ball, 500};
  gs.mart_price_count = 1;
  PIF_EXPECT_EQ(world::mart_price(gs, sd, ball), 500);
  PIF_EXPECT_EQ(world::mart_price(gs, sd, potion), world::item_price(sd, potion));
  PIF_EXPECT_EQ(world::mart_max_buy(gs, sd, ball), 2);
  PIF_EXPECT_EQ(int(world::mart_buy(gs, sd, ball, 2, nullptr)), int(world::MartResult::Done));
  PIF_EXPECT_EQ(gs.money, 0);
}

PIF_TEST(mart_buys_with_premier_ball_and_sells_for_half) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static world::ScriptData sd;
  PIF_EXPECT_EQ(sd.load(pack), true);
  static world::GameState gs;
  gs = world::GameState{};
  gs.money = 3000;
  const uint32_t ball = symbol_hash("POKEBALL"), premier = symbol_hash("PREMIERBALL");
  const uint32_t parcel = symbol_hash("OAKSPARCEL"), potion = symbol_hash("POTION");
  const uint32_t stock[4] = {ball, parcel, potion, symbol_hash("NOTANITEM")};
  static screens::MartScreen mart;
  mart.open(&gs, &sd, stock, 4, false, "");
  PIF_EXPECT_EQ(mart.shown(), 3);  // unknown items drop out, as GameData::Item.get would fail
  Driver dr;
  dr.stack.push(&mart, dr.ui);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Pok\xC3\xA9 Ball"), true);
  PIF_EXPECT_EQ(dr.p.has("$200"), true);
  PIF_EXPECT_EQ(dr.p.has("$3,000"), true);
  PIF_EXPECT_EQ(dr.p.has("Welcome! How may I serve you?"), true);
  dr.step(Act::Confirm);  // A on the first row
  PIF_EXPECT_EQ(mart.choosing_quantity(), true);
  dr.step(Act::Right);  // +10, as pbChooseNumber
  PIF_EXPECT_EQ(mart.quantity(), 11);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("How many would you like?"), true);
  PIF_EXPECT_EQ(dr.p.has("$2,200"), true);
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(gs.money, 800);
  PIF_EXPECT_EQ(gs.item_quantity(ball), 11);
  PIF_EXPECT_EQ(gs.item_quantity(premier), 1);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Here you are! Thank you!"), true);
  dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("throw in a Premier Ball"), true);
  dr.step(Act::Confirm);
  // A key item costs nothing here, is bought once and leaves the stock.
  dr.step(Act::Down);
  dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("You want Oak's Parcel."), true);  // wrapped over two lines
  PIF_EXPECT_EQ(dr.p.has("$0. OK?"), true);
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(gs.item_quantity(parcel), 1);
  dr.step(Act::Confirm);  // "Here you are!"
  PIF_EXPECT_EQ(mart.shown(), 2);
  // Not enough money.
  gs.money = 100;
  dr.step(Act::Up);
  dr.step(Act::Up);
  dr.step(Act::Down);  // back on the first row (the tabs sit above it)
  dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("You don't have enough money."), true);
  dr.step(Act::Confirm);
  // Sell: half price; key items can't be sold.
  dr.step(Act::NextPage);
  PIF_EXPECT_EQ(mart.tab() == screens::MartScreen::Tab::Sell, true);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("x11  $100"), true);
  dr.step(Act::Confirm);
  dr.step(Act::Down);  // wraps from 1 to the maximum
  PIF_EXPECT_EQ(mart.quantity(), 11);
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(gs.money, 1200);
  PIF_EXPECT_EQ(gs.item_quantity(ball), 0);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Turned over the Pok\xC3\xA9 Ball and received $1,100."), true);
  dr.step(Act::Confirm);
  world::MartResult r = world::mart_sell(gs, sd, parcel, 1, nullptr);
  PIF_EXPECT_EQ(r == world::MartResult::CantSell, true);
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(dr.stack.empty(), true);
}

PIF_TEST(pc_storage_moves_swaps_and_keeps_an_able_pokemon) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static mon::MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  static world::GameState gs;
  gs = world::GameState{};
  mon::Rng rng;
  mon::Pokemon a, b, c;
  mon::create_pokemon(d, 1, 5, 1, rng, &a);
  mon::create_pokemon(d, 2, 7, 1, rng, &b);
  mon::create_pokemon(d, 3, 9, 1, rng, &c);
  gs.party.add(a);
  gs.party.add(b);
  gs.pc[3] = c;
  b.hp = 0;
  gs.party.mons[1].hp = 0;  // fainted: a is the only able one
  using world::BoxLoc;
  using R = world::PokemonStorage::Result;
  world::PokemonStorage st;
  st.attach(&gs);
  // pbHold refuses the last able party member.
  PIF_EXPECT_EQ(st.hold(BoxLoc{-1, 0}) == R::LastPokemon, true);
  // The fainted one can go: the party closes up.
  PIF_EXPECT_EQ(st.hold(BoxLoc{-1, 1}) == R::Done, true);
  PIF_EXPECT_EQ(gs.party.count, 1);
  PIF_EXPECT_EQ(st.put(BoxLoc{0, 0}) == R::Done, true);
  PIF_EXPECT_EQ(gs.pc[0].level, 7);
  // Swapping the last able one for a fainted one is refused, for an able one allowed.
  PIF_EXPECT_EQ(st.hold(BoxLoc{0, 0}) == R::Done, true);
  PIF_EXPECT_EQ(st.put(BoxLoc{-1, 0}) == R::LastPokemon, true);
  st.cancel();
  PIF_EXPECT_EQ(gs.pc[0].level, 7);
  PIF_EXPECT_EQ(st.hold(BoxLoc{0, 3}) == R::Done, true);
  PIF_EXPECT_EQ(st.put(BoxLoc{-1, 0}) == R::Done, true);  // swap: now holding a
  PIF_EXPECT_EQ(gs.party.mons[0].level, 9);
  PIF_EXPECT_EQ(st.holding() && st.held().level == 5, true);
  PIF_EXPECT_EQ(st.put(BoxLoc{-1, 4}) == R::Done, true);  // empty party spot: joins at the end
  PIF_EXPECT_EQ(gs.party.count, 2);
  PIF_EXPECT_EQ(gs.party.mons[1].level, 5);

  // The screen: tap a box Pokémon, tap a party spot.
  static screens::StorageScreen pc;
  pc.open(&gs, &d, nullptr);
  Driver dr;
  dr.stack.push(&pc, dr.ui);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Box 1  (1/30)"), true);
  PIF_EXPECT_EQ(dr.p.has("Lv7"), true);
  // The first tap opens its menu; Move picks it up, a tap puts it down.
  dr.tap(screens::StorageScreen::cell_rect(0));
  PIF_EXPECT_EQ(pc.storage().holding(), false);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("is selected."), true);
  PIF_EXPECT_EQ(dr.p.has("Withdraw") && dr.p.has("Release") && !dr.p.has("Summary"), true);
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(pc.storage().holding(), true);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Holding"), true);
  dr.tap(screens::StorageScreen::party_rect(5));
  PIF_EXPECT_EQ(pc.storage().holding(), false);
  PIF_EXPECT_EQ(gs.party.count, 3);
  PIF_EXPECT_EQ(gs.party.mons[2].level, 7);
  // Y: picks up at once.
  dr.step(Act::Aux);
  dr.tap(screens::StorageScreen::party_rect(2));
  PIF_EXPECT_EQ(pc.storage().holding(), true);
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(pc.storage().holding(), false);
  PIF_EXPECT_EQ(gs.party.count, 3);
  // R changes box; B leaves.
  dr.step(Act::NextPage);
  PIF_EXPECT_EQ(pc.box(), 1);
  dr.step(Act::PrevPage);
  dr.step(Act::PrevPage);
  PIF_EXPECT_EQ(pc.box(), 39);
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(dr.stack.empty(), true);
}

PIF_TEST(pc_storage_holds_releases_and_sorts_many) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static mon::MonData d;
  d.load(pack);
  static world::GameState gs;
  gs = world::GameState{};
  mon::Rng rng;
  auto make = [&](int species, int level) {
    mon::Pokemon m;
    mon::create_pokemon(d, static_cast<uint32_t>(species), level, 1, rng, &m);
    return m;
  };
  using world::BoxLoc;
  using S = world::PokemonStorage;
  using R = S::Result;
  gs.party.add(make(1, 5));
  gs.party.add(make(2, 6));
  gs.party.add(make(3, 7));
  gs.pc[0] = make(3, 4);
  gs.pc[1] = make(1, 9);
  gs.pc[7] = make(2, 2);
  gs.pc[29] = make(1, 1);
  S st;
  st.attach(&gs);
  // A rectangle over the corner: three Pokémon, level by level.
  const uint32_t corner = S::rectangle(0, 7, 0);
  PIF_EXPECT_EQ(corner, 0b11000011u);
  PIF_EXPECT_EQ(st.count(0, corner), 3);
  st.sort(d, 0, corner, world::SortBy::Level, false);
  PIF_EXPECT_EQ(gs.pc[0].level == 2 && gs.pc[1].level == 4 && gs.pc[6].level == 9 && !gs.pc[7].exists(), true);
  st.sort(d, 0, corner, world::SortBy::Number, true);
  PIF_EXPECT_EQ(gs.pc[0].body == 3 && gs.pc[1].body == 2 && gs.pc[6].body == 1, true);
  st.sort(d, 0, corner, world::SortBy::Reverse, false);
  PIF_EXPECT_EQ(gs.pc[0].body == 1 && gs.pc[1].body == 2 && gs.pc[6].body == 3, true);
  st.sort(d, 0, corner, world::SortBy::Shuffle, false);
  PIF_EXPECT_EQ(st.count(0, corner), 3);
  st.sort(d, 0, corner, world::SortBy::Species, false);  // Birdo, Leafo, Rocko
  PIF_EXPECT_EQ(gs.pc[0].body == 2 && gs.pc[1].body == 1 && gs.pc[6].body == 3, true);
  // In the same shape where it fits, else in the nearest free places.
  PIF_EXPECT_EQ(st.hold_many(0, corner) == R::Done, true);
  PIF_EXPECT_EQ(st.group_count() == 3 && gs.pc_count() == 1, true);
  PIF_EXPECT_EQ(st.put_many(BoxLoc{39, 8}) == R::Done, true);
  PIF_EXPECT_EQ(gs.pc[39 * 30 + 8].body == 2 && gs.pc[39 * 30 + 9].body == 1 && gs.pc[39 * 30 + 14].body == 3, true);
  st.hold_many(39, S::rectangle(39, 0, 29));
  PIF_EXPECT_EQ(st.put_many(BoxLoc{0, 28}) == R::Done, true);  // 29 is taken
  PIF_EXPECT_EQ(gs.pc_count() == 4 && gs.pc[28].body == 2 && st.box_count(0) == 4, true);
  // The party: never all of them, and called off it is as it was.
  PIF_EXPECT_EQ(st.hold_many(-1, 7) == R::LastPokemon, true);
  PIF_EXPECT_EQ(st.release_many(-1, 7) == R::LastPokemon, true);
  PIF_EXPECT_EQ(st.hold_many(-1, 3) == R::Done, true);
  PIF_EXPECT_EQ(gs.party.count, 1);
  st.cancel_many();
  PIF_EXPECT_EQ(gs.party.count == 3 && gs.party.mons[0].level == 5 && gs.party.mons[1].level == 6 && gs.party.mons[2].level == 7,
                true);
  PIF_EXPECT_EQ(st.release_many(-1, 6) == R::Done, true);
  PIF_EXPECT_EQ(gs.party.count, 1);
  // One at a time.
  PIF_EXPECT_EQ(st.release(BoxLoc{-1, 0}) == R::LastPokemon, true);
  gs.pc[28].egg_steps = 100;
  PIF_EXPECT_EQ(st.release(BoxLoc{0, 28}) == R::Egg, true);
  PIF_EXPECT_EQ(st.release_many(0, S::rectangle(0, 0, 29)) == R::Egg, true);
  PIF_EXPECT_EQ(st.release(BoxLoc{0, 29}) == R::Done, true);
  PIF_EXPECT_EQ(gs.pc_count(), 3);
  PIF_EXPECT_EQ(st.withdraw(BoxLoc{0, 28}) == R::Done, true);
  PIF_EXPECT_EQ(gs.party.count == 2 && gs.pc_count() == 2, true);
  PIF_EXPECT_EQ(st.store(BoxLoc{-1, 1}, 12) == R::Done && gs.pc[360].egg(), true);
  // Caught Pokémon go to the box last looked at, then to the first with room.
  gs.current_box = 5;
  PIF_EXPECT_EQ(gs.store_in_pc(make(1, 3)), 5);
  for (int i = 150; i < 180; ++i) gs.pc[i] = make(1, 3);
  PIF_EXPECT_EQ(gs.store_in_pc(make(1, 3)), 0);
  PIF_EXPECT_EQ(int(gs.current_box), 0);
  for (mon::Pokemon& p : gs.pc) p = make(1, 1);
  PIF_EXPECT_EQ(gs.store_in_pc(make(1, 3)), -2);
  PIF_EXPECT_EQ(gs.pc_count(), 1200);
  st.hold(BoxLoc{0, 0});
  PIF_EXPECT_EQ(st.store(BoxLoc{0, 0}, 3) == R::BoxFull, true);
}

PIF_TEST(pc_screen_menus) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static mon::MonData d;
  d.load(pack);
  static world::ScriptData sd;
  sd.load(pack);
  static world::GameState gs;
  gs = world::GameState{};
  mon::Rng rng;
  mon::Pokemon a, b, c;
  mon::create_pokemon(d, 1, 9, 1, rng, &a);
  mon::create_pokemon(d, 2, 4, 1, rng, &b);
  mon::create_pokemon(d, 1, 3, 1, rng, &c);
  gs.party.add(a);
  gs.party.add(c);
  gs.pc[0] = b;
  const uint32_t potion = symbol_hash("POTION"), splicers = symbol_hash("DNASPLICERS"), infinite = symbol_hash("INFINITESPLICERS");
  gs.add_item(potion, 1);
  gs.add_item(splicers, 1);
  gs.party.mons[0].item = d.item_number(symbol_hash("LEFTOVERS"));
  static screens::StorageScreen pc;
  static screens::SummaryScreen summary;
  static screens::FusionScreen fusion;
  static screens::EvolutionScreen evo;
  static screens::KeyboardScreen keys;
  static screens::BagScreen bag;
  screens::StorageScreen::Links l;
  l.summary = &summary, l.fusion = &fusion, l.evolution = &evo, l.keyboard = &keys, l.bag = &bag, l.items = &sd;
  pc.connect(l);
  pc.open(&gs, &d, nullptr);
  Driver dr;
  dr.stack.push(&pc, dr.ui);
  dr.step();
  // Picks the answer with this label off the question on screen.
  auto answer = [&](std::initializer_list<const char*> order, const char* want) {
    dr.step();
    int i = 0;
    for (const char* o : order) {
      PIF_EXPECT_EQ(dr.p.has(o), true);
      if (!std::strcmp(o, want)) dr.tap(screens::ChoicePanel::choice_rect(i, static_cast<int>(order.size())));
      ++i;
    }
  };
  const std::initializer_list<const char*> kMenu = {"Move", "Summary", "Fuse", "Nickname", "Withdraw", "Item", "Release", "Cancel"};
  const std::initializer_list<const char*> kPartyMenu = {"Move", "Summary", "Fuse", "Nickname", "Store", "Item", "Release", "Cancel"};
  const std::initializer_list<const char*> kFusedMenu = {"Move",     "Summary", "Unfuse",  "Reverse", "Nickname",
                                                         "Withdraw", "Item",    "Release", "Cancel"};
  const ui::Rect box0 = screens::StorageScreen::cell_rect(0), party0 = screens::StorageScreen::party_rect(0);
  // Summary and back.
  dr.tap(box0);
  answer(kMenu, "Summary");
  PIF_EXPECT_EQ(dr.stack.top() == &summary, true);
  dr.step(Act::Cancel);
  dr.step();
  PIF_EXPECT_EQ(dr.stack.top() == &pc && gs.pc[0].body == 2 && gs.pc[0].level == 4, true);
  // Item: gives the Potion, then takes it back.
  dr.tap(box0);
  answer(kMenu, "Item");
  PIF_EXPECT_EQ(dr.stack.top() == &bag, true);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Give"), true);
  dr.tap(264, 222);
  dr.step();
  PIF_EXPECT_EQ(gs.pc[0].item == d.item_number(potion) && gs.item_quantity(potion) == 0, true);
  PIF_EXPECT_EQ(dr.p.has("is now being held."), true);
  dr.step(Act::Confirm);
  dr.tap(box0);
  answer(kMenu, "Item");
  answer({"Yes", "No"}, "Yes");
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(gs.pc[0].item == 0 && gs.item_quantity(potion) == 1, true);
  // Nickname.
  dr.tap(box0);
  answer(kMenu, "Nickname");
  dr.tap(screens::KeyboardScreen::key_rect(0));
  dr.step(Act::Start);
  dr.step();
  PIF_EXPECT_EQ(dr.stack.top() == &pc && gs.pc[0].nickname[0] != 0 && gs.pc[0].nickname[1] == 0, true);
  // Fuse: the party's first with the one in the box. The splicers go, the item comes back.
  dr.tap(party0);
  answer(kPartyMenu, "Fuse");
  answer({"(1)", "Cancel"}, "(1)");
  dr.step(Act::Confirm);  // "Select a Pokémon to fuse it with"
  PIF_EXPECT_EQ(pc.storage().holding() && gs.party.count == 1, true);
  dr.tap(box0);
  answer({"Fuse", "Swap", "Stop fusing", "Cancel"}, "Fuse");
  PIF_EXPECT_EQ(dr.stack.top() == &fusion, true);
  for (int i = 0; i < 3000 && dr.stack.top() == &fusion; ++i) {
    using Q = screens::FusionScreen::Req;
    const Q q = fusion.request();
    dr.step(q == Q::Message || q == Q::Confirm || q == Q::Choice || q == Q::Preview ? Act::Confirm
            : q == Q::Forget                                                        ? Act::Cancel
                                                                                    : Act::None);
  }
  dr.step();
  PIF_EXPECT_EQ(gs.pc[0].body == 2 && gs.pc[0].head == 1 && !pc.storage().holding(), true);
  PIF_EXPECT_EQ(gs.item_quantity(splicers), 0);
  PIF_EXPECT_EQ(gs.item_quantity(symbol_hash("LEFTOVERS")), 1);
  PIF_EXPECT_EQ(gs.party.count == 1 && gs.pc_count() == 1, true);
  // Reverse with the one-time item: the halves and their EXP change places.
  gs.add_item(symbol_hash("DNAREVERSER"), 1);
  const uint32_t body_exp = gs.pc[0].body_exp, head_exp = gs.pc[0].head_exp;
  dr.tap(box0);
  answer(kFusedMenu, "Reverse");
  answer({"Yes", "No"}, "Yes");
  for (int i = 0; i < 3000 && dr.stack.top() == &evo; ++i)
    dr.step(evo.request() == screens::EvolutionScreen::Req::Message ? Act::Confirm : Act::None);
  dr.step();
  PIF_EXPECT_EQ(gs.pc[0].body == 1 && gs.pc[0].head == 2, true);
  PIF_EXPECT_EQ(gs.pc[0].body_exp == head_exp && gs.pc[0].head_exp == body_exp, true);
  PIF_EXPECT_EQ(gs.item_quantity(symbol_hash("DNAREVERSER")), 0);
  // Unfuse with the Infinite Splicers, which stay: the head lands in the same box.
  gs.add_item(infinite, 1);
  dr.tap(box0);
  answer({"Move", "Summary", "Unfuse", "Nickname", "Withdraw", "Item", "Release", "Cancel"}, "Unfuse");
  answer({"(1)", "Cancel"}, "(1)");
  for (int i = 0; i < 3000 && dr.stack.top() == &fusion; ++i) dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(gs.pc[0].body == 1 && gs.pc[0].head == 0 && gs.pc[1].body == 2 && gs.party.count == 1, true);
  PIF_EXPECT_EQ(gs.item_quantity(infinite), 1);
  // Release: No comes first.
  dr.tap(box0);
  answer(kMenu, "Release");
  dr.step();
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(gs.pc[0].exists(), true);
  dr.tap(box0);
  answer(kMenu, "Release");
  answer({"No", "Yes"}, "Yes");
  PIF_EXPECT_EQ(gs.pc[0].exists(), false);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Bye-bye,"), true);
  dr.step(Act::Confirm);
  // The box's own menu: jump, then select all there and sort.
  dr.step(Act::Alt);
  answer({"Jump to a box", "Select all", "Wallpaper", "Name this box", "Cancel"}, "Jump to a box");
  dr.step();
  dr.tap(screens::StorageScreen::box_rect(39));
  PIF_EXPECT_EQ(pc.box(), 39);
  dr.step(Act::Alt);
  answer({"Jump to a box", "Wallpaper", "Name this box", "Cancel"}, "Name this box");
  for (int i = 0; i < 12; ++i) dr.tap(1, 1), dr.step();
  dr.tap(screens::KeyboardScreen::key_rect(0));
  dr.step(Act::Start);
  dr.step();
  PIF_EXPECT_EQ(gs.box_names[39][0] != 0, true);
  // Select: two corners.
  gs.pc[39 * 30 + 1] = a;
  gs.pc[39 * 30 + 6] = b;
  dr.step(Act::Aux);
  dr.step(Act::Aux);
  dr.tap(box0);
  dr.tap(screens::StorageScreen::cell_rect(7));
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Selected 2 Pok"), true);
  answer({"Move", "Sort", "Release", "Cancel"}, "Sort");
  dr.step();
  dr.tap(screens::ChoicePanel::choice_rect(6, 12));  // Level
  answer({"Lowest to highest", "Highest to lowest", "Cancel"}, "Lowest to highest");
  PIF_EXPECT_EQ(gs.pc[39 * 30].level == 4 && gs.pc[39 * 30 + 1].level == 9, true);
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(dr.stack.empty(), true);
}

PIF_TEST(bag_items_for_one_pokemon) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static mon::MonData d;
  d.load(pack);
  mon::Rng rng;
  mon::Pokemon m;
  mon::create_pokemon(d, 1, 5, 1, rng, &m);
  char msg[160];
  auto use = [&](const char* item) { return mon::use_special_item(symbol_hash(item), d, &m, "Leafo", msg, sizeof msg); };
  using U = mon::UseResult;
  PIF_EXPECT_EQ(use("INCUBATOR") == U::NoEffect, true);
  m.egg_steps = 100;
  PIF_EXPECT_EQ(use("INCUBATOR_NORMAL") == U::NoEffect && m.egg_steps == 67, true);
  PIF_EXPECT_EQ(use("INCUBATOR") == U::Used && m.egg_steps == 1, true);
  PIF_EXPECT_EQ(use("INCUBATOR") == U::NoEffect && !std::strcmp(msg, "The egg is already ready to hatch!"), true);
  PIF_EXPECT_EQ(use("RAGECANDYBAR") == U::NoEffect, true);
  m.egg_steps = 0;
  PIF_EXPECT_EQ(use("RAGECANDYBAR") == U::Used && m.level == 4, true);
  PIF_EXPECT_EQ(std::strcmp(msg, "Leafo dropped to Lv. 4!"), 0);
  m.gender = 0;
  PIF_EXPECT_EQ(use("TRANSGENDERSTONE") == U::Used && m.gender == 1, true);
  m.gender = 2;
  PIF_EXPECT_EQ(use("TRANSGENDERSTONE") == U::NoEffect, true);
  PIF_EXPECT_EQ(use("POTION") == U::NotHandled, true);
  // Whatever a capsule offers is one of the species' abilities, and not the one it has.
  for (int species : {1, 2, 3})
    for (const char* item : {"ABILITYCAPSULE", "SECRETCAPSULE"}) {
      mon::create_pokemon(d, static_cast<uint32_t>(species), 5, 1, rng, &m);
      uint8_t to[mon::kMaxAbilityChoices];
      const int n = mon::capsule_abilities(symbol_hash(item), d, m, to);
      for (int i = 0; i < n; ++i) {
        const uint16_t old = m.ability;
        mon::set_ability(d, &m, to[i]);
        PIF_EXPECT_EQ(m.ability != mon::kNone16 && (m.ability != old || i > 0) && m.ability_index == to[i], true);
      }
    }
}

PIF_TEST(pc_keeps_items_and_draws_wallpapers) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static mon::MonData d;
  d.load(pack);
  static world::ScriptData sd;
  sd.load(pack);
  static world::GameState gs;
  gs = world::GameState{};
  constexpr uint32_t kPotion = symbol_hash("POTION");
  static screens::PcScreen pc;
  static screens::StorageScreen boxes;
  static screens::BagScreen bag;
  static screens::PartyScreen party;
  pc.connect(&boxes, &bag, &party);
  using Step = screens::PcScreen::Step;
  Driver dr;
  // The one at home: withdraw the Potion that is in it from the start.
  pc.open(&gs, &sd, &d, nullptr, true);
  dr.stack.push(&pc, dr.ui);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Mailbox"), true);
  dr.step(Act::Confirm);
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(pc.step() == Step::Withdraw, true);
  dr.step();
  dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Withdrew 1 "), true);
  PIF_EXPECT_EQ(gs.stored_count == 0 && gs.item_quantity(kPotion) == 1, true);
  dr.step(Act::Confirm);
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(pc.step() == Step::Items, true);
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(std::strcmp(pc.message().text(), "There are no items."), 0);
  dr.step(Act::Confirm);
  // Deposit 3 of 5.
  gs.add_item(kPotion, 4);
  dr.tap(screens::ChoicePanel::choice_rect(1, 4));
  dr.step();
  dr.step();
  PIF_EXPECT_EQ(dr.stack.top() == &bag && dr.p.has("Deposit"), true);
  bag.enter(dr.ui);
  dr.step();
  dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("How many do you want to deposit?"), true);
  dr.step(Act::Up);
  dr.step(Act::Up);
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(gs.stored_quantity(kPotion) == 3 && gs.item_quantity(kPotion) == 2, true);
  dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(dr.stack.top() == &bag, true);  // and the next
  dr.step(Act::Cancel);
  dr.step();
  PIF_EXPECT_EQ(dr.stack.top() == &pc && pc.step() == Step::Items, true);
  // Toss 1.
  dr.tap(screens::ChoicePanel::choice_rect(2, 4));
  dr.step();
  dr.step(Act::Confirm);
  dr.step();
  dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Is it OK to throw away 1 "), true);
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(gs.stored_quantity(kPotion), 2);
  dr.step(Act::Confirm);
  dr.step(Act::Cancel);  // the list
  dr.step(Act::Cancel);  // Item Storage
  dr.step(Act::Cancel);  // Turn Off
  PIF_EXPECT_EQ(dr.stack.empty(), true);

  // The Wallpaper Lottery, once there is a quest journal and a quest is done.
  gs.mon_rng.state = 12345;
  gs.add_item(symbol_hash("DEVONSCOPE"), 1);
  gs.set_variable(98, 1);
  pc.open(&gs, &sd, &d, nullptr, false);
  dr.stack.push(&pc, dr.ui);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Wallpaper Lottery") && dr.p.has("Log Off") && gs.quest_points() == 1, true);
  dr.tap(screens::ChoicePanel::choice_rect(2, 4));
  dr.step();
  dr.tap(screens::ChoicePanel::choice_rect(0, 3));
  PIF_EXPECT_EQ(pc.step() == Step::Prize && gs.quest_points() == 0, true);
  int won = -1;
  for (int i = 16; i < world::GameState::kWallpapers; ++i)
    if (gs.has_wallpaper(i)) won = i;
  PIF_EXPECT_EQ(won >= 16, true);
  for (int i = 0; i < 120 && !pc.message().active(); ++i) dr.step();
  PIF_EXPECT_EQ(std::strncmp(pc.message().text(), "Obtained a new wallpaper: ", 26), 0);
  dr.step(Act::Confirm);
  dr.step();
  dr.step();
  PIF_EXPECT_EQ(pc.step() == Step::Pcs, true);
  // The boxes: the new one can be picked.
  dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(dr.stack.top() == &boxes, true);
  dr.step(Act::Alt);
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Wallpaper"), true);
  dr.tap(screens::ChoicePanel::choice_rect(1, 3));
  dr.step();
  PIF_EXPECT_EQ(dr.p.has("Pick the wallpaper."), true);
  dr.step(Act::Up);  // from the first round to the last, the one won
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(gs.wallpaper(0), won);
  dr.step(Act::Cancel);
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(dr.stack.empty(), true);
}

PIF_TEST(bag_uses_party_wide_items_and_the_box_link) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static mon::MonData d;
  d.load(pack);
  static world::ScriptData sd;
  sd.load(pack);
  static world::GameState gs;
  gs = world::GameState{};
  mon::Rng rng;
  mon::Pokemon a;
  mon::create_pokemon(d, 1, 9, 1, rng, &a);
  gs.party.add(a);
  gs.party.add(a);
  gs.party.mons[1].hp = 0;
  static screens::PartyScreen party;
  static screens::BagScreen bag;
  static screens::StorageScreen pc;
  bag.set_pc(&pc);
  Driver dr;
  auto use = [&](const char* item) {
    while (gs.bag_count()) gs.add_item(gs.bag_item(0), -gs.bag_quantity(0));
    gs.add_item(symbol_hash(item), 1);
    bag.open(&gs, &sd, &d, &party, nullptr);
    if (dr.stack.empty()) dr.stack.push(&bag, dr.ui);
    dr.step();
    dr.tap(264, 222);
    dr.step();
  };
  use("SACREDASH");
  PIF_EXPECT_EQ(dr.p.has("HP was restored."), true);
  PIF_EXPECT_EQ(gs.party.mons[1].hp == a.stats[mon::kHp] && gs.bag_count() == 0, true);
  use("SACREDASH");
  PIF_EXPECT_EQ(dr.p.has("It won't have any effect.") && gs.bag_count() == 1, true);
  use("EXPALL");
  PIF_EXPECT_EQ(gs.item_quantity(symbol_hash("EXPALLOFF")) == 1 && gs.item_quantity(symbol_hash("EXPALL")) == 0, true);
  gs.map_id = 304;
  use("BOXLINK");
  PIF_EXPECT_EQ(dr.p.has("network coverage"), true);
  gs.map_id = 78;
  use("BOXLINK");
  PIF_EXPECT_EQ(dr.stack.top() == &pc, true);
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(dr.stack.top() == &bag, true);
}

// The Start menu and the party are laid out differently in each style (D-132).
PIF_TEST(menus_work_in_every_style) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  static mon::MonData data;
  const bool mons = load(bytes, pack) && data.load(pack);
  for (int style = 0; style < ui::kThemeStyles; ++style) {
    ui::set_theme_style(style);
    {
      using screens::StartMenuScreen;
      static StartMenuScreen menu;
      screens::StartMenuInfo info;
      info.player_name = "Red";
      info.party = 1;
      info.town_map = info.quests = info.pokedex = true;
      menu.open(info);
      Driver d;
      d.stack.push(&menu, d.ui);
      d.step();
      test::expect_good_layout(d.ui, "Start menu");
      PIF_EXPECT_EQ(d.ui.widget_count(), StartMenuScreen::kTiles + 1);
      d.tap(StartMenuScreen::card_rect());
      PIF_EXPECT_EQ(menu.action() == StartMenuScreen::Action::Card, true);
    }
    if (!mons) continue;
    mon::Rng rng;
    mon::Party party;
    for (int i = 0; i < mon::kPartySize; ++i) {
      mon::Pokemon m;
      mon::create_pokemon(data, 1 + (i & 1), 5 + i, 1, rng, &m);
      party.add(m);
    }
    static screens::PartyScreen scr;
    static screens::SummaryScreen summary;
    for (int i = 0; i < mon::kPartySize; ++i) {
      scr.open(&data, &party, nullptr, &summary, "Red", 1);
      Driver d;
      d.stack.push(&scr, d.ui);
      d.step();
      test::expect_good_layout(d.ui, "party");
      d.tap(screens::PartyScreen::card_rect(i));
      PIF_EXPECT_EQ(scr.sheet_open(), true);
      d.step();
      test::expect_good_layout(d.ui, "party, one picked");
    }
  }
  ui::set_theme_style(0);
}

PIF_TEST(start_menu_quit_asks_to_save_first) {
  using screens::StartMenuScreen;
  char t[48];
  StartMenuScreen::since_text(-1, t, sizeof t);
  PIF_EXPECT_EQ(std::strcmp(t, "Not saved yet"), 0);
  StartMenuScreen::since_text(192, t, sizeof t);
  PIF_EXPECT_EQ(std::strcmp(t, "3 min 12 s ago"), 0);
  StartMenuScreen::since_text(45, t, sizeof t);
  PIF_EXPECT_EQ(std::strcmp(t, "45 s ago"), 0);
  static StartMenuScreen menu;
  screens::StartMenuInfo info;
  info.player_name = "Red";
  info.party = 1;
  info.since_save = 192;
  // Bag closes the menu with its action.
  {
    Driver d;
    menu.open(info);
    d.stack.push(&menu, d.ui);
    d.tap(StartMenuScreen::tile_rect(2));
    PIF_EXPECT_EQ(d.stack.empty(), true);
    PIF_EXPECT_EQ(menu.action() == StartMenuScreen::Action::Bag, true);
  }
  // Quit asks first and shows the last save; Back returns; Save and quit.
  {
    Driver d;
    menu.open(info);
    d.stack.push(&menu, d.ui);
    d.tap(StartMenuScreen::tile_rect(7));
    PIF_EXPECT_EQ(menu.confirming_quit(), true);
    d.step();
    PIF_EXPECT_EQ(d.p.has("Save before quitting?"), true);
    PIF_EXPECT_EQ(d.p.has("Last saved: 3 min 12 s ago"), true);
    d.step(Act::Cancel);
    PIF_EXPECT_EQ(menu.confirming_quit(), false);
    PIF_EXPECT_EQ(d.stack.empty(), false);
    d.tap(StartMenuScreen::tile_rect(7));
    d.tap(160, 102);  // Save and quit
    PIF_EXPECT_EQ(d.stack.empty(), true);
    PIF_EXPECT_EQ(menu.action() == StartMenuScreen::Action::SaveAndQuit, true);
  }
  // START (or B) closes it with nothing chosen.
  {
    Driver d;
    menu.open(info);
    d.stack.push(&menu, d.ui);
    d.step();
    d.step(Act::Start);
    PIF_EXPECT_EQ(d.stack.empty(), true);
    PIF_EXPECT_EQ(menu.action() == StartMenuScreen::Action::None, true);
  }
  // The Pokédex and the map can't be picked before the player has them.
  for (const bool have : {false, true}) {
    Driver d;
    info.pokedex = info.town_map = have;
    for (const auto& [tile, action] : {std::pair{0, StartMenuScreen::Action::Dex}, std::pair{3, StartMenuScreen::Action::Map}}) {
      menu.open(info);
      d.stack.push(&menu, d.ui);
      d.tap(StartMenuScreen::tile_rect(tile));
      PIF_EXPECT_EQ(d.stack.empty(), have);
      PIF_EXPECT_EQ(menu.action() == action, have);
      if (!have) d.stack.pop();
    }
  }
}

PIF_TEST(pokedex_lists_what_was_seen_and_reads_its_entries) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static mon::MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  static world::GameState gs;
  gs.set_dex_seen(1);
  gs.set_dex_seen(2);
  gs.set_dex_owned(2);
  const uint32_t fusion = 1 * 10 + 2;  // body Leafo, head Birdo
  gs.set_dex_seen(fusion);
  static mon::DexPack none;
  static screens::PokedexScreen dex;
  static std::vector<uint32_t> cries;
  cries.clear();
  dex.open(&d, &gs, &none, nullptr, [](uint32_t s, void*) { cries.push_back(s); }, nullptr);
  Driver dr;
  dr.stack.push(&dex, dr.ui);
  dr.step();
  PIF_EXPECT_EQ(dex.count(), 3);
  PIF_EXPECT_EQ(dr.p.has("001  Leafo"), true);
  PIF_EXPECT_EQ(dr.p.has("Seen 3   Owned 1"), true);
  PIF_EXPECT_EQ(dr.p.has("????? Pok"), true);
  // A page turns to the next one, and cries.
  dr.step(Act::Confirm);
  dr.step();
  PIF_EXPECT_EQ(dex.on_page(), true);
  PIF_EXPECT_EQ(dr.p.has("Catch one to read"), true);
  dr.step(Act::NextPage);
  dr.step();
  PIF_EXPECT_EQ(dex.selected(), 2u);
  PIF_EXPECT_EQ(dr.p.has("Height 0.7 m  (2'04\")"), true);
  PIF_EXPECT_EQ(cries.size(), size_t{2});
  dr.step(Act::Cancel);
  dr.step();
  PIF_EXPECT_EQ(dex.on_page(), false);
  PIF_EXPECT_EQ(dex.selected(), 2u);
  // Only what was owned; then a search by number.
  dr.tap(240, 15);
  PIF_EXPECT_EQ(dex.count(), 1);
  dr.tap(80, 15);
  dr.step(Act::Alt);
  dr.step();
  dr.tap(screens::KeyboardScreen::key_rect(0));  // 1
  dr.tap(screens::KeyboardScreen::key_rect(1));  // 2
  dr.step(Act::Start);
  dr.step();
  PIF_EXPECT_EQ(dex.count(), 1);
  PIF_EXPECT_EQ(dex.selected(), fusion);
  dr.step(Act::Cancel);  // the whole list again, at the same one
  dr.step();
  PIF_EXPECT_EQ(dex.count(), 3);
  PIF_EXPECT_EQ(dex.selected(), fusion);
  dr.step(Act::Cancel);
  PIF_EXPECT_EQ(dr.stack.empty(), true);
}

PIF_TEST(trainer_card_backgrounds_are_bought_and_changed) {
  using screens::CardScreen;
  static world::GameState gs;
  gs = world::GameState{};
  const uint32_t blue = gs.card;
  gs.money = 400;
  static CardScreen scr;
  const world::CardData cards;  // no names
  const uint32_t sold[2] = {111, 222};
  {
    Driver d;
    scr.open(&gs, &cards, sold, 2, 250);
    d.stack.push(&scr, d.ui);
    d.step();
    d.step(Act::Down);
    d.step(Act::Confirm);
    d.step(Act::Confirm);  // Purchase
    PIF_EXPECT_EQ(scr.bought() && gs.has_card(222) && !gs.has_card(111), true);
    PIF_EXPECT_EQ(gs.money, 150);
    PIF_EXPECT_EQ(gs.card, blue);
    d.step(Act::Confirm);  // Use it
    PIF_EXPECT_EQ(gs.card, 222u);
    PIF_EXPECT_EQ(d.stack.empty(), true);
  }
  {
    Driver d;
    scr.open(&gs, &cards, sold, 1, 250);
    d.stack.push(&scr, d.ui);
    d.step();
    d.step(Act::Confirm);
    d.step(Act::Confirm);
    PIF_EXPECT_EQ(scr.bought() || gs.has_card(111) || gs.money != 150, false);  // too expensive
  }
  {
    Driver d;
    scr.open(&gs, &cards, nullptr, 0, 0);  // the player's own: it starts on the one in use
    d.stack.push(&scr, d.ui);
    d.step();
    d.step(Act::Up);
    d.step(Act::Confirm);
    PIF_EXPECT_EQ(gs.card, blue);
    d.step(Act::Cancel);
    PIF_EXPECT_EQ(d.stack.empty(), true);
  }
}

PIF_TEST(options_dpad_reaches_the_buttons_under_the_rows) {
  struct Host : screens::UpdateHost {
    int checks = 0;
    void check_updates() override { ++checks; }
    const char* update_status() override { return ""; }
  } host;
  world::Options o;
  static screens::OptionsScreen scr;
  scr.set_update_host(&host);
  scr.open(&o);
  Driver d;
  d.stack.push(&scr, d.ui);
  d.step();
  for (int i = 0; i < screens::OptionsScreen::kRows; ++i) d.step(Act::Down);
  d.step(Act::Right);
  d.step(Act::Left);
  d.step(Act::Right);
  d.step(Act::Confirm);
  PIF_EXPECT_EQ(host.checks, 1);
  d.step(Act::Left);
  d.step(Act::Confirm);  // Done
  PIF_EXPECT_EQ(d.stack.empty(), true);
}

// In a game there are two more pages: its challenge and autosave options.
PIF_TEST(options_pages_change_the_game_being_played) {
  using GS = world::GameState;
  static GS gs;
  gs = GS{};
  world::Options o;
  static screens::OptionsScreen scr;
  scr.open(&o, &gs);
  Driver d;
  d.stack.push(&scr, d.ui);
  d.step();
  d.step(Act::NextPage);
  d.step();
  PIF_EXPECT_EQ(d.p.has("Difficulty"), true);
  const auto row = [](int i) { return screens::OptionsScreen::row_rect(i); };
  d.tap(row(0));  // Normal -> Hard
  PIF_EXPECT_EQ(int(gs.difficulty()), int(GS::kHard));
  d.tap(row(0));  // -> Easy
  PIF_EXPECT_EQ(int(gs.difficulty()), int(GS::kEasy));
  PIF_EXPECT_EQ(gs.switch_on(GS::kSwitchHard), false);
  for (int i = 1; i < 6; ++i) d.tap(row(i));
  const GS::Challenge& c = gs.challenge;
  PIF_EXPECT_EQ(c.level_caps && c.set_style && c.no_reviving && c.no_heals_battle && c.no_heals_field, true);
  d.tap(row(2));
  PIF_EXPECT_EQ(c.set_style, false);
  d.step(Act::NextPage);
  d.step();
  PIF_EXPECT_EQ(d.p.has("When healing"), true);
  d.tap(row(0));
  PIF_EXPECT_EQ(gs.autosave_on(), true);
  d.tap(row(2));
  PIF_EXPECT_EQ(gs.switch_on(GS::kSwitchAutosaveWin), true);
  d.step(Act::NextPage);  // round to the first page
  d.step();
  d.tap(row(1));
  PIF_EXPECT_EQ(o.text_speed, world::Options::kTextInstant);
  d.step(Act::Cancel);
  PIF_EXPECT_EQ(d.stack.empty(), true);
  // On the launch screen no game is loaded: no other pages.
  scr.open(&o);
  d.stack.push(&scr, d.ui);
  d.step();
  d.step(Act::NextPage);
  d.step();
  PIF_EXPECT_EQ(d.p.has("Difficulty"), false);
  d.step(Act::Cancel);
}

// The Bag's items under "No heals" and "No reviving".
PIF_TEST(challenge_options_stop_medicine) {
  mon::Pokemon p;
  p.body = 1;
  p.level = 10;
  p.stats[mon::kHp] = 40;
  p.hp = 10;
  char msg[160];
  mon::UseContext ctx;
  ctx.no_healing = ctx.no_reviving = true;
  const auto use = [&](const char* item) { return mon::use_medicine(symbol_hash(item), &p, "Leafo", msg, sizeof msg, ctx); };
  PIF_EXPECT_EQ(int(use("POTION")), int(mon::UseResult::NoEffect));
  PIF_EXPECT_EQ(std::strcmp(msg, "Your challenge options prevent healing!"), 0);
  PIF_EXPECT_EQ(int(use("FULLRESTORE")), int(mon::UseResult::NoEffect));
  PIF_EXPECT_EQ(p.hp, 10);
  p.status = mon::Status::Poison;
  PIF_EXPECT_EQ(int(use("ANTIDOTE")), int(mon::UseResult::Used));  // not healing HP
  p.hp = 0;
  PIF_EXPECT_EQ(int(use("REVIVE")), int(mon::UseResult::NoEffect));
  PIF_EXPECT_EQ(int(use("MAXREVIVE")), int(mon::UseResult::NoEffect));
  PIF_EXPECT_EQ(p.hp, 0);
  ctx.no_healing = ctx.no_reviving = false;
  PIF_EXPECT_EQ(int(use("REVIVE")), int(mon::UseResult::Used));
  PIF_EXPECT_EQ(p.hp, 20);
}

PIF_TEST(options_change_style_and_round_trip) {
  world::Options o;
  PIF_EXPECT_EQ(o.reveal_per_frame(), 3);  // IF's default text speed
  static screens::OptionsScreen scr;
  Driver d;
  scr.open(&o);
  d.stack.push(&scr, d.ui);
  d.step();
  PIF_EXPECT_EQ(ui::theme().pixel, 1);  // Fusion Lab is the default (D-062)
  for (int style = 1; style <= ui::kThemeStyles; ++style) {  // through the others and back (D-132)
    d.step(Act::Right);
    PIF_EXPECT_EQ(int(o.ui_style), style % ui::kThemeStyles);
    PIF_EXPECT_EQ(ui::theme_style(), int(o.ui_style));
  }
  d.step(Act::Left);
  PIF_EXPECT_EQ(int(o.ui_style), 3);
  PIF_EXPECT_EQ(ui::theme().pixel, 1);
  d.tap(screens::OptionsScreen::row_rect(1));  // Text speed: Fast -> Instant
  PIF_EXPECT_EQ(o.text_speed, world::Options::kTextInstant);
  d.tap(screens::OptionsScreen::row_rect(2));  // Music volume 80% -> 90%
  PIF_EXPECT_EQ(o.music_volume, 9);
  d.tap(screens::OptionsScreen::row_rect(4));
  PIF_EXPECT_EQ(o.run_style, 1);
  d.tap(screens::OptionsScreen::row_rect(5));  // Battle effects: On -> Off
  PIF_EXPECT_EQ(o.battle_effects, 0);
  d.step(Act::Cancel);
  PIF_EXPECT_EQ(d.stack.empty(), true);
  PIF_EXPECT_EQ(scr.changed(), true);
  uint8_t buf[world::Options::kBytes];
  PIF_EXPECT_EQ(o.encode(buf, sizeof buf), world::Options::kBytes);
  world::Options back;
  PIF_EXPECT_EQ(back.decode(buf, sizeof buf), true);
  PIF_EXPECT_EQ(back.ui_style, 3);
  PIF_EXPECT_EQ(back.text_speed, world::Options::kTextInstant);
  PIF_EXPECT_EQ(back.run_style, 1);
  PIF_EXPECT_EQ(back.music_volume, 9);
  PIF_EXPECT_EQ(back.se_volume, 8);
  PIF_EXPECT_EQ(back.battle_effects, 0);
  buf[4] = 5;  // the file before battle effects, a byte shorter: they are on
  PIF_EXPECT_EQ(back.decode(buf, world::Options::kLeastBytes), true);
  PIF_EXPECT_EQ(back.battle_effects, 1);
  PIF_EXPECT_EQ(back.music_volume, 9);
  buf[4] = 1;  // a version 1 file: volumes keep their defaults
  PIF_EXPECT_EQ(back.decode(buf, sizeof buf), true);
  PIF_EXPECT_EQ(back.music_volume, 8);
  buf[0] = 'X';
  PIF_EXPECT_EQ(back.decode(buf, sizeof buf), false);
  ui::set_theme_style(0);
}

namespace {
class Host : public screens::LaunchHost {
 public:
  int deletes = 0, options = 0;
  Music music = Music::Title;
  bool delete_ok = true;
  void launch_music(Music m) override { music = m; }
  bool delete_slot(int) override {
    ++deletes;
    return delete_ok;
  }
  void options_closed(bool) override { ++options; }
};

struct Launch {
  Host host;
  world::Options opts;
  screens::SlotInfo slots[world::kSaveSlots];
  screens::OptionsScreen options;
  screens::SlotScreen slot_scr;
  screens::CreditsScreen credits;
  screens::LaunchScreen launch;
  Driver dr;
  void open(int last_slot, const char* cred = nullptr) {
    screens::LaunchScreen::Setup s;
    s.slots = slots;
    s.last_slot = last_slot;
    s.host = &host;
    s.options = &opts;
    s.options_screen = &options;
    s.slot_screen = &slot_scr;
    s.credits_screen = &credits;
    s.credits = cred;
    s.credits_len = cred ? std::strlen(cred) : 0;
    s.version = "PIF-3DS vtest";
    launch.open(s);
    dr.stack.push(&launch, dr.ui);
  }
};

void used_slot(screens::SlotInfo* s, const char* name, const char* where) {
  static world::GameState gs;
  std::strcpy(gs.player_name, name);
  gs.play_seconds = 3600 + 60;
  s->fill(gs, where);
}
}  // namespace

PIF_TEST(save_slot_paths_and_delete) {
  char path[64];
  PIF_EXPECT_EQ(world::save_slot_path("sd", 0, path, sizeof path), true);
  PIF_EXPECT_EQ(std::strcmp(path, "sd/game.sav"), 0);  // the old single save is slot 1
  PIF_EXPECT_EQ(world::save_slot_path("sd", 2, path, sizeof path), true);
  PIF_EXPECT_EQ(std::strcmp(path, "sd/game3.sav"), 0);
  PIF_EXPECT_EQ(world::save_slot_path("sd", 3, path, sizeof path), false);
  PIF_EXPECT_EQ(world::save_slot_path("sd", 0, path, 6), false);
  const char* p = "/tmp/pif_slot_test.sav";
  for (const char* suffix : {"", ".tmp", ".bak"}) {
    char name[64];
    std::snprintf(name, sizeof name, "%s%s", p, suffix);
    std::FILE* f = std::fopen(name, "wb");
    PIF_EXPECT_EQ(f != nullptr, true);
    if (f) std::fclose(f);
  }
  PIF_EXPECT_EQ(world::delete_save_file(p), true);
  PIF_EXPECT_EQ(std::fopen(p, "rb") == nullptr, true);
  PIF_EXPECT_EQ(world::delete_save_file(p), true);  // nothing left is fine
}

PIF_TEST(options_keep_last_slot) {
  world::Options o;
  o.last_slot = 2;
  uint8_t buf[world::Options::kBytes];
  PIF_EXPECT_EQ(o.encode(buf, sizeof buf), world::Options::kBytes);
  world::Options r;
  PIF_EXPECT_EQ(r.decode(buf, sizeof buf), true);
  PIF_EXPECT_EQ(int(r.last_slot), 2);
  buf[4] = 2;  // a version 2 file: no last slot yet
  buf[11] = 0;
  PIF_EXPECT_EQ(r.decode(buf, sizeof buf), true);
  PIF_EXPECT_EQ(int(r.last_slot), 0);
  buf[4] = 9;
  PIF_EXPECT_EQ(r.decode(buf, sizeof buf), false);
}

PIF_TEST(options_old_files_default_to_fusion_lab) {
  world::Options o;
  uint8_t buf[world::Options::kBytes];
  o.encode(buf, sizeof buf);
  world::Options r;
  for (int v = 3; v <= 4; ++v)  // the code-drawn styles (removed, D-071) all become Fusion Lab
    for (int style = 0; style < 6; ++style) {
      buf[4] = static_cast<uint8_t>(v);
      buf[5] = static_cast<uint8_t>(style);
      PIF_EXPECT_EQ(r.decode(buf, sizeof buf), true);
      PIF_EXPECT_EQ(int(r.ui_style), 0);
    }
  buf[4] = 5;  // current files keep a later style's number
  buf[5] = 2;
  PIF_EXPECT_EQ(r.decode(buf, sizeof buf), true);
  PIF_EXPECT_EQ(int(r.ui_style), 2);
  buf[5] = 9;
  PIF_EXPECT_EQ(r.decode(buf, sizeof buf), true);
  PIF_EXPECT_EQ(int(r.ui_style), 0);
}

PIF_TEST(launch_screen_title_then_continue_last_slot) {
  static Launch l;
  l = Launch();
  used_slot(&l.slots[0], "Red", "Pallet Town");
  used_slot(&l.slots[2], "Leaf", "Viridian City");
  l.open(2);
  l.dr.step();
  PIF_EXPECT_EQ(l.launch.on_title(), true);
  PIF_EXPECT_EQ(l.dr.p.has("Touch the screen to start"), true);
  l.dr.tap(160, 120);
  PIF_EXPECT_EQ(l.launch.on_title(), false);
  l.dr.step();
  PIF_EXPECT_EQ(l.dr.p.has("Continue - Slot 3"), true);
  PIF_EXPECT_EQ(l.dr.p.has("Leaf"), true);
  l.dr.step(Act::Confirm);  // A on the focused Continue card
  PIF_EXPECT_EQ(int(l.launch.choice()), int(screens::LaunchScreen::Choice::Continue));
  PIF_EXPECT_EQ(l.launch.slot(), 2);
  PIF_EXPECT_EQ(l.dr.stack.empty(), true);
}

PIF_TEST(launch_new_game_takes_the_first_empty_slot) {
  static Launch l;
  l = Launch();
  used_slot(&l.slots[0], "Red", "Pallet Town");
  l.open(0);
  l.dr.step(Act::Start);
  PIF_EXPECT_EQ(l.launch.on_title(), false);
  l.dr.tap(82, 160);  // New Game (Fusion Lab layout)
  PIF_EXPECT_EQ(int(l.launch.choice()), int(screens::LaunchScreen::Choice::NewGame));
  PIF_EXPECT_EQ(l.launch.slot(), 1);

  // No save at all: New Game is the big button, slot 1.
  static Launch e;
  e = Launch();
  e.open(0);
  e.dr.step(Act::Confirm);
  e.dr.step();
  PIF_EXPECT_EQ(e.dr.p.has("Continue"), false);
  e.dr.step(Act::Confirm);
  PIF_EXPECT_EQ(int(e.launch.choice()), int(screens::LaunchScreen::Choice::NewGame));
  PIF_EXPECT_EQ(e.launch.slot(), 0);
}

PIF_TEST(slot_list_deletes_and_picks) {
  static Launch l;
  l = Launch();
  for (int i = 0; i < world::kSaveSlots; ++i) used_slot(&l.slots[i], "Red", "Route 1");
  l.slots[1].state = screens::SlotInfo::State::Damaged;
  std::strcpy(l.slots[1].problem, "the checksum does not match (damaged)");
  l.open(0);
  l.dr.step(Act::Confirm);
  // All slots used: New Game opens the slot list with a note.
  l.dr.tap(82, 160);  // New Game (Fusion Lab layout)
  PIF_EXPECT_EQ(l.dr.stack.top() == &l.slot_scr, true);
  l.dr.step();
  PIF_EXPECT_EQ(l.dr.p.has("All slots are in use"), true);
  PIF_EXPECT_EQ(l.dr.p.has("Damaged save"), true);
  // Delete mode, pick slot 3, confirm.
  l.dr.tap(238, 219);
  l.dr.tap(screens::SlotScreen::card_rect(2));
  l.dr.step();
  PIF_EXPECT_EQ(l.dr.p.has("Delete Slot 3?"), true);
  l.dr.tap(238, 216);
  PIF_EXPECT_EQ(l.host.deletes, 1);
  PIF_EXPECT_EQ(int(l.slots[2].state), int(screens::SlotInfo::State::Empty));
  l.dr.step();
  PIF_EXPECT_EQ(l.dr.p.has("Slot 3 was deleted."), true);
  l.dr.step(Act::Confirm);  // close the message
  // A damaged slot asks before starting over.
  l.dr.tap(screens::SlotScreen::card_rect(1));
  l.dr.step();
  PIF_EXPECT_EQ(l.dr.p.has("Slot 2 can't be read."), true);
  l.dr.step(Act::Cancel);
  // The emptied slot starts a new game; the launch screen pops after it.
  l.dr.tap(screens::SlotScreen::card_rect(2));
  PIF_EXPECT_EQ(l.dr.stack.top() == &l.launch, true);
  l.dr.step();
  PIF_EXPECT_EQ(l.dr.stack.empty(), true);
  PIF_EXPECT_EQ(int(l.launch.choice()), int(screens::LaunchScreen::Choice::NewGame));
  PIF_EXPECT_EQ(l.launch.slot(), 2);
}

PIF_TEST(credits_roll_game_then_port_credits) {
  static Launch l;
  l = Launch();
  l.open(0, "Pok\xC3\xA9mon Infinite Fusion\nBy Chardub\n\nMaps:\nChardub<s>Kiwikelly\n");
  l.dr.step(Act::Confirm);
  l.dr.tap(238, 205);  // Credits (Fusion Lab layout)
  PIF_EXPECT_EQ(l.dr.stack.top() == &l.credits, true);
  PIF_EXPECT_EQ(int(l.host.music), int(screens::LaunchHost::Music::Credits));
  PIF_EXPECT_EQ(std::strcmp(l.credits.line(1), "By Chardub"), 0);
  PIF_EXPECT_EQ(std::strcmp(l.credits.line(4), "Chardub<s>Kiwikelly"), 0);
  bool port = false;
  for (int i = 0; i < l.credits.line_count(); ++i) port |= std::strstr(l.credits.line(i), "not affiliated") != nullptr;
  PIF_EXPECT_EQ(port, true);
  // Scrolling the start into view draws the split line as two halves.
  for (int i = 0; i < 400; ++i) l.dr.step();
  PIF_EXPECT_EQ(l.credits.scroll() > -160, true);
  PIF_EXPECT_EQ(l.dr.p.has("Kiwikelly"), true);
  PIF_EXPECT_EQ(l.dr.p.has("<s>"), false);
  l.dr.step(Act::Confirm);  // Pause (focused)
  PIF_EXPECT_EQ(l.credits.paused(), true);
  l.dr.step(Act::Cancel);
  PIF_EXPECT_EQ(int(l.host.music), int(screens::LaunchHost::Music::Title));
  PIF_EXPECT_EQ(l.dr.stack.top() == &l.launch, true);
  // Without a CRED record the fallback names the game's author.
  l.credits.open(nullptr, 0, nullptr, 151, 1, nullptr);
  PIF_EXPECT_EQ(std::strstr(l.credits.line(1), "Chardub") != nullptr, true);
}

PIF_TEST(hall_of_fame_shows_the_team_then_the_record) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load(bytes, pack)) return;
  static mon::MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  static world::GameState gs;
  std::strcpy(gs.player_name, "Red");
  mon::Rng rng;
  gs.party.count = 2;
  PIF_EXPECT_EQ(mon::create_pokemon(d, 1, 5, 1234, rng, &gs.party.mons[0]), true);
  PIF_EXPECT_EQ(mon::create_pokemon(d, 2, 6, 1234, rng, &gs.party.mons[1]), true);
  static int cries = 0;
  screens::HallOfFameScreen hall;
  hall.open(&d, &gs, nullptr, [](uint32_t, void*) { ++cries; }, nullptr);
  Driver dr;
  dr.stack.push(&hall, dr.ui);
  using Step = screens::HallOfFameScreen::Step;
  const int each = screens::HallOfFameScreen::kSlide + screens::HallOfFameScreen::kStay;
  for (int i = 0; i < 2 * each; ++i) dr.step(Act::Confirm);  // the team can't be skipped
  PIF_EXPECT_EQ(cries, 2);
  PIF_EXPECT_EQ(int(hall.step()), int(Step::Welcome));
  for (int i = 0; i < 30; ++i) dr.step();
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(int(hall.step()), int(Step::Record));
  for (int i = 0; i < 30; ++i) dr.step();
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(dr.stack.empty(), true);
}
