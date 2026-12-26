// Clothes, hats and hair: the fixture's WEAR record and wear.pak, and the
// shop, wardrobe and dye screen driven with buttons.
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core/bytes.h"
#include "core/symbol.h"
#include "fixture_files.h"
#include "screens/hat.h"
#include "screens/memo.h"
#include "screens/wear.h"
#include "test.h"
#include "ui/touch.h"
#include "world/wear.h"

using namespace pif;
using namespace pif::ui;
using pif::screens::rect_of;
using world::GameState;
using world::WearData;
using world::WearKind;

namespace {
void put32(std::vector<uint8_t>& b, uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
}

// A WEAR record: three hats, two hairstyles, two pieces of clothing.
struct Record {
  struct Row {
    const char *id, *tag;
    int price, looks;
  };
  static constexpr Row kRows[] = {{"red", "DEFAULT", 100, 1}, {"cap", "PEWTER", 200, 1}, {"lost", "PEWTER", 1, 0}, {"red", "DEFAULT", 10, 3},
                                  {"bald", "X", 0, 1},        {"red", "DEFAULT", 300, 1}, {"suit", "PEWTER", 400, 1}};
  std::vector<uint8_t> b;
  WearData wear;
  Record() {
    const uint32_t n = 7, strings = 8 + 24 * n + 4 * n;
    for (int c : {3, 2, 2, 7}) b.push_back(static_cast<uint8_t>(c)), b.push_back(0);
    std::string text(1, '\0');
    uint32_t i = 0;
    for (const Row& r : kRows) {
      put32(b, symbol_hash(r.id));
      for (int k = 0; k < 2; ++k) put32(b, strings + static_cast<uint32_t>(text.size()));
      put32(b, strings);
      put32(b, static_cast<uint32_t>(r.price));
      b.push_back(static_cast<uint8_t>(i++));
      b.push_back(0);
      b.push_back(1);
      b.push_back(static_cast<uint8_t>(r.looks));
      text += r.id;
      text += '\0';
    }
    for (const Row& r : kRows) put32(b, symbol_hash(r.tag));
    b.insert(b.end(), text.begin(), text.end());
    PackRecord rec;
    rec.data = b.data();
    rec.size = static_cast<uint32_t>(b.size());
    wear.load(rec);
  }
};

class NullPainter : public Painter {
 public:
  void rect(float, float, float, float, uint32_t, float) override {}
  void text(float, float, const char*, float, uint32_t, Align, float) override {}
  float text_width(const char* s, float scale) override { return static_cast<float>(std::strlen(s)) * 12.0f * scale; }
  void battler(int, float, float, float, bool, float) override {}
};

struct Driver {
  NullPainter p;
  Ui ui;
  TouchTracker tt;
  BottomStack stack;
  void step(Act a = Act::None) {
    InputFrame f;
    f.act = a;
    f.touch = tt.touch();
    ui.begin(f, p);
    stack.update(ui);
    ui.end();
    if (Screen* s = stack.top()) s->draw_top(p);
    if (tt.touch().released) tt.feed(false, 0, 0);
  }
  void tap(Rect r) {
    for (bool on : {true, true, false}) {
      tt.feed(on, r.cx(), r.cy());
      step();
    }
  }
};

constexpr uint32_t kRed = symbol_hash("red"), kCap = symbol_hash("cap"), kSuit = symbol_hash("suit"), kBald = symbol_hash("bald");
using Mode = world::GameRequest::WearMode;
}  // namespace

PIF_TEST(wear_data_finds_items_and_tags) {
  const Record r;
  PIF_EXPECT_EQ(r.wear.count(WearKind::Hat) == 3 && r.wear.count(WearKind::Hair) == 2 && r.wear.count(WearKind::Clothes) == 2, true);
  WearData::Item it;
  PIF_EXPECT_EQ(r.wear.find(WearKind::Clothes, kSuit, &it) && it.price == 400 && std::strcmp(it.name, "suit") == 0, true);
  PIF_EXPECT_EQ(r.wear.find(WearKind::Hat, kSuit, &it), false);
  PIF_EXPECT_EQ(r.wear.has_tag(WearKind::Hat, 1, symbol_hash("PEWTER")) && !r.wear.has_tag(WearKind::Hat, 0, symbol_hash("PEWTER")), true);
  // Cut short: nothing instead of a read past the end.
  PackRecord cut;
  cut.data = r.b.data();
  for (cut.size = 0; cut.size < r.b.size(); cut.size += 3) {
    WearData w;
    w.load(cut);
    PIF_EXPECT_EQ(w.count(WearKind::Hat) == 0 || cut.data[cut.size - 1] == 0, true);
  }
}

PIF_TEST(look_is_composed_from_the_fixture_pack) {
  const char* dir = std::getenv("PIF_FIXTURE_DIR");
  std::vector<uint8_t> bytes;
  PackView pack;
  if (!dir || !fixture::read_all((std::string(dir) + "/data.pak").c_str(), bytes) ||
      pack.open(bytes.data(), bytes.size(), PackKind::Data) != PackError::None) {
    std::printf("  skip: no fixture\n");
    return;
  }
  WearData wear;
  wear.load(pack.find(fourcc("WEAR")));
  WearData::Item it;
  PIF_EXPECT_EQ(wear.find(WearKind::Hat, kRed, &it) && it.price == 500 && it.looks == 1, true);
  static uint8_t mem[64 * 1024];
  Arena arena(mem, sizeof mem);
  static world::LookPainter painter;
  PIF_EXPECT_EQ(painter.open((std::string(dir) + "/data.pak").c_str(), &wear, arena), false);  // another kind of pack
  PIF_EXPECT_EQ(painter.open((std::string(dir) + "/wear.pak").c_str(), &wear, arena), true);
  static uint8_t px[world::LookPainter::kSheet * world::LookPainter::kSheet * 4];
  world::Look look;
  look.clothes = look.hair = look.hat = kRed;
  PIF_EXPECT_EQ(painter.compose(look, world::LookPainter::Walk, px), true);
  // The fixture's 32x32 body and its half-transparent red clothes (the hat's
  // frames are as wide as real ones, so only its first column lands here).
  const uint8_t* under = px + (31 * world::LookPainter::kSheet + 20) * 4;
  PIF_EXPECT_EQ(under[0] > 140 && under[1] < 60 && under[3] == 255, true);
  PIF_EXPECT_EQ(px[0] == 255 && px[1] == 255, true);  // the hat
  PIF_EXPECT_EQ(px[(40 * world::LookPainter::kSheet) * 4 + 3] == 0, true);
  look.hat = 0;
  PIF_EXPECT_EQ(painter.compose(look, world::LookPainter::Walk, px) && px[0] < 255, true);
  PIF_EXPECT_EQ(painter.compose(look, world::LookPainter::Portrait, px), false);  // the fixture has none
  painter.close();
}

PIF_TEST(a_pokemon_puts_on_one_of_the_players_hats) {
  const char* dir = std::getenv("PIF_FIXTURE_DIR");
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!dir || !fixture::read_all((std::string(dir) + "/data.pak").c_str(), bytes) ||
      pack.open(bytes.data(), bytes.size(), PackKind::Data) != PackError::None)
    return;
  static mon::MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  const Record r;
  static GameState gs;
  mon::Rng rng;
  mon::Pokemon m;
  mon::create_pokemon(d, 1, 5, 1, rng, &m);
  static screens::HatScreen hats;
  using Step = screens::HatScreen::Step;
  hats.connect(&gs, &r.wear);
  gs.add_outfit(kRed ^ GameState::kHatBit);
  gs.add_outfit(kCap ^ GameState::kHatBit);
  PIF_EXPECT_EQ(hats.allowed(m), false);  // before the lady on map 357
  gs.set_switch(770, true);
  PIF_EXPECT_EQ(hats.allowed(m), true);
  m.egg_steps = 5;
  PIF_EXPECT_EQ(hats.allowed(m), false);
  m.egg_steps = 0;
  Driver dr;
  const auto open = [&] {
    hats.open(&d, nullptr, &m);
    dr.stack.push(&hats, dr.ui);
    dr.step();
  };
  open();
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(hats.step() == Step::Pick && hats.preview().id != 0 && m.hat.id == 0, true);
  const uint32_t first = hats.preview().id;
  dr.step(Act::Right);
  PIF_EXPECT_EQ(hats.preview().id != first, true);
  dr.step(Act::Right);
  PIF_EXPECT_EQ(hats.preview().id, first);  // two hats, round again
  dr.step(Act::PrevPage);
  dr.step(Act::NextPage);
  PIF_EXPECT_EQ(hats.preview().flip_x && hats.preview().flip_y && hats.preview().y == -60, true);
  dr.step(Act::NextPage);
  PIF_EXPECT_EQ(!hats.preview().flip_y && hats.preview().y == 0, true);
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(hats.step() == Step::Place, true);
  // The pen moves it half as far as the picture above, which is twice the size.
  for (int x : {100, 100, 112, 124, 140}) {
    dr.tt.feed(true, x, 90);
    dr.step();
  }
  dr.tt.feed(false, 0, 0);
  dr.step();
  PIF_EXPECT_EQ(hats.preview().x > 8 && hats.preview().x <= 20 && hats.preview().y == 0, true);
  dr.step(Act::Alt);
  dr.step(Act::Confirm);  // Yes, reset
  PIF_EXPECT_EQ(hats.preview().x == 0 && !hats.preview().flip_x && hats.preview().id == first && hats.step() == Step::Place, true);
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(m.hat.id, first);
  dr.step(Act::Confirm);  // the message
  dr.step();
  PIF_EXPECT_EQ(dr.stack.empty(), true);
  open();
  dr.tap(screens::ChoicePanel::choice_rect(1, 3));
  dr.step();
  PIF_EXPECT_EQ(hats.step() == Step::Remove, true);
  dr.step(Act::Confirm);
  PIF_EXPECT_EQ(m.hat.id, 0u);
}

PIF_TEST(trainer_memo_tells_where_a_pokemon_came_from) {
  const char* dir = std::getenv("PIF_FIXTURE_DIR");
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!dir || !fixture::read_all((std::string(dir) + "/data.pak").c_str(), bytes) ||
      pack.open(bytes.data(), bytes.size(), PackKind::Data) != PackError::None)
    return;
  static mon::MonData d;
  d.load(pack);
  mon::Rng rng;
  mon::Pokemon m;
  mon::create_pokemon(d, 1, 5, 1, rng, &m);
  static GameState gs;
  gs.unix_time = 1798246800 + 3600;  // 26 December 2026, an hour slept away
  gs.set_variable(79, 3600);
  gs.stamp_obtained(&m, 78);
  for (uint8_t& iv : m.iv) iv = 3;
  m.iv[mon::kSpeed] = 31;
  screens::MemoText t;
  screens::write_memo(d, nullptr, m, &t);
  PIF_EXPECT_EQ(t.n, 5);
  PIF_EXPECT_EQ(std::strcmp(t.line[1], "26 December, 2026"), 0);
  PIF_EXPECT_EQ(std::strcmp(t.line[2], "Faraway place") == 0 && t.place[2], true);
  PIF_EXPECT_EQ(std::strcmp(t.line[3], "Met at Lv. 5."), 0);
  PIF_EXPECT_EQ(std::strcmp(t.line[4], "Alert to sounds."), 0);
  m.egg_steps = 100;
  m.memo.day_care = true;
  screens::write_memo(d, nullptr, m, &t);
  PIF_EXPECT_EQ(t.n == 4 && std::strcmp(t.line[3], "Day-Care Couple.") == 0, true);
  mon::hatch(d, &m, 1, 86, false, rng);
  screens::write_memo(d, nullptr, m, &t);
  PIF_EXPECT_EQ(t.n == 7 && std::strcmp(t.line[3], "Egg received.") == 0 && std::strcmp(t.line[5], "Egg hatched.") == 0, true);
}

PIF_TEST(clothes_are_bought_worn_and_dyed) {
  const Record r;
  static GameState gs;
  gs = GameState{};
  gs.set_variable(52, 1);  // a boy
  gs.start_outfit();
  gs.money = 500;
  static screens::WearScreen scr;
  const uint32_t stock[2] = {kRed, kSuit};
  {
    Driver d;
    scr.open(&gs, &r.wear, Mode::Shop, WearKind::Clothes, stock, 2, false);
    d.stack.push(&scr, d.ui);
    d.step();
    d.step(Act::Down);
    PIF_EXPECT_EQ(scr.preview().clothes == kSuit && gs.clothes != kSuit, true);  // only tried on
    d.step(Act::Confirm);
    d.step(Act::Confirm);  // Yes
    PIF_EXPECT_EQ(gs.has_outfit(kSuit) && gs.money == 100 && gs.clothes != kSuit, true);
    d.step(Act::Confirm);  // Put it on
    PIF_EXPECT_EQ(gs.clothes, kSuit);
    d.step(Act::Up);
    d.step(Act::Confirm);
    d.step(Act::Confirm);  // the red ones are the player's: no money needed
    PIF_EXPECT_EQ(gs.clothes == kRed && gs.money == 100, true);
    d.step(Act::Cancel);
    PIF_EXPECT_EQ(d.stack.empty() && !scr.dyed(), true);
  }
  {
    Driver d;  // dyeing: up twice, down once, confirm
    scr.open(&gs, &r.wear, Mode::Dye, WearKind::Clothes, nullptr, 0, false);
    d.stack.push(&scr, d.ui);
    d.step();
    d.tap(rect_of(164, 40, 148, 40));
    d.tap(rect_of(164, 40, 148, 40));
    d.tap(rect_of(8, 40, 148, 40));
    PIF_EXPECT_EQ(scr.preview().clothes_dye, 10);
    PIF_EXPECT_EQ(gs.look().clothes_dye, 0);
    d.tap(rect_of(8, 144, 304, 40));
    PIF_EXPECT_EQ(d.stack.empty() && scr.dyed() && gs.look().clothes_dye == 10, true);
  }
  {
    Driver d;  // "Never mind" keeps the old color
    scr.open(&gs, &r.wear, Mode::Dye, WearKind::Clothes, nullptr, 0, false);
    d.stack.push(&scr, d.ui);
    d.step();
    d.tap(rect_of(8, 40, 148, 40));
    d.step(Act::Cancel);
    PIF_EXPECT_EQ(d.stack.empty() && !scr.dyed() && gs.look().clothes_dye == 10, true);
  }
}

PIF_TEST(salon_and_wardrobe_change_the_look) {
  const Record r;
  static GameState gs;
  gs = GameState{};
  gs.set_variable(52, 1);
  gs.start_outfit();
  gs.add_outfit(kCap ^ GameState::kHatBit);
  static screens::WearScreen scr;
  {
    Driver d;
    scr.open(&gs, &r.wear, Mode::Shop, WearKind::Hair, &kBald, 1, true);
    d.stack.push(&scr, d.ui);
    d.step();
    PIF_EXPECT_EQ(scr.preview().hair, kRed);  // the player's own comes first
    d.tap(rect_of(100, 208, 66, 28));         // 3 colors: the next is the first
    PIF_EXPECT_EQ(scr.preview().hair_version, 1);
    d.step(Act::Cancel);
    PIF_EXPECT_EQ(d.stack.empty() && gs.hair_version == 1 && gs.worn_hair() == kRed, true);
  }
  {
    Driver d;
    scr.open(&gs, &r.wear, Mode::Shop, WearKind::Hair, &kBald, 1, true);
    d.stack.push(&scr, d.ui);
    d.step();
    d.step(Act::Down);
    d.step(Act::Confirm);
    d.step(Act::Confirm);
    PIF_EXPECT_EQ(gs.hair, kBald);
  }
  {
    Driver d;
    scr.open(&gs, &r.wear, Mode::Wardrobe, WearKind::Hat, nullptr, 0, false);
    d.stack.push(&scr, d.ui);
    d.step();
    d.step(Act::Confirm);  // no hat on: straight on the head
    PIF_EXPECT_EQ(gs.hat == kRed && !gs.hat2, true);
    d.step(Act::Down);
    d.step(Act::Confirm);
    d.tap(screens::WearScreen::ask_rect(1, 3));  // Under the other
    PIF_EXPECT_EQ(gs.hat == kRed && gs.hat2 == kCap, true);
    d.step(Act::Confirm);
    d.tap(screens::WearScreen::ask_rect(1, 3));  // Swap hats
    PIF_EXPECT_EQ(gs.hat == kCap && gs.hat2 == kRed, true);
    d.step(Act::Confirm);
    d.step(Act::Confirm);  // Take it off
    PIF_EXPECT_EQ(!gs.hat && gs.hat2 == kRed, true);
  }
}

PIF_TEST(quick_changes_go_back_to_what_was_worn) {
  static GameState gs;
  gs = GameState{};
  gs.set_variable(52, 1);
  gs.set_switch(1037, true);
  gs.hat = kRed;
  gs.favorite = {kSuit, kCap, kRed};
  gs.change_into(gs.favorite);
  PIF_EXPECT_EQ(gs.outfit() == gs.favorite, true);
  gs.change_into(gs.favorite);
  PIF_EXPECT_EQ(gs.worn_clothes() == kRed && gs.hat == kRed && !gs.hat2, true);
  gs.wear_rocket_outfit(false);  // not wearing it: nothing to take off
  PIF_EXPECT_EQ(gs.hat, kRed);
  gs.wear_rocket_outfit(true);
  PIF_EXPECT_EQ(gs.in_rocket_outfit(), true);
  gs.wear_rocket_outfit(false);
  PIF_EXPECT_EQ(gs.worn_clothes() == kRed && gs.hat == kRed, true);
}
