// The battle as a coroutine (battle/session.h): a scripted "player" answers
// the session's requests frame by frame, as the battle screen does.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "battle/session.h"
#include "core/bytes.h"
#include "core/pack.h"
#include "core/symbol.h"
#include "mon/mon_data.h"
#include "mon/trainers.h"
#include "test.h"

using namespace pif;
using namespace pif::mon;
using battle::BattleSession;
using battle::operator""_h;

namespace {
bool load_fixture(std::vector<uint8_t>& bytes, PackView& pack) {
  const char* dir = std::getenv("PIF_FIXTURE_DIR");
  if (!dir) {
    std::printf("  skip: PIF_FIXTURE_DIR not set\n");
    return false;
  }
  char path[512];
  std::snprintf(path, sizeof path, "%s/data.pak", dir);
  FILE* f = std::fopen(path, "rb");
  if (!f) return false;
  std::fseek(f, 0, SEEK_END);
  bytes.resize(static_cast<size_t>(std::ftell(f)));
  std::fseek(f, 0, SEEK_SET);
  const bool ok = std::fread(bytes.data(), 1, bytes.size(), f) == bytes.size();
  std::fclose(f);
  return ok && pack.open(bytes.data(), bytes.size(), PackKind::Data) == PackError::None;
}

class TestPeer : public battle::Peer {
 public:
  Party* party = nullptr;
  int balls = 0;
  int stored = 0, seen = 0, owned_n = 0;
  bool has_item(uint32_t item) override { return item == "POKEBALL"_h && balls > 0; }
  void consume_item(uint32_t) override { --balls; }
  void return_item(uint32_t) override { ++balls; }
  const char* item_name(uint32_t) override { return "Poké Ball"; }
  bool owned(uint32_t) override { return false; }
  int owned_count() override { return owned_n; }
  bool storage_full() override { return false; }
  void set_seen(uint32_t) override { ++seen; }
  void set_owned(uint32_t) override { ++owned_n; }
  bool has_pokedex() override { return true; }
  int store_pokemon(const Pokemon& p) override {
    ++stored;
    if (party->add(p)) return -1;
    pc = p;
    return 0;
  }
  int party_size() override { return party->count; }
  bool swap_into_party(int index, const Pokemon& p) override {
    pc = party->mons[index];
    party->mons[index] = p;
    ++swaps;
    return true;
  }
  bool keep_or_release() override { return island; }
  bool release_for(int index, const Pokemon& p) override {
    party->mons[index] = p;
    ++released;
    return true;
  }
  Pokemon pc;
  int swaps = 0, released = 0;
  bool island = false;
};

struct Player {
  bool throw_balls = false;
  bool switches = false;  // "Yes" to "Will you switch your Pokémon?"
  const char* nickname = nullptr;  // null: "No" to the nickname question
  int team_full_choice = 1;  // Choice: 0 add to party, 1 store
  int pick_member = -1;      // Party with a prompt
  int choices = 0;
  std::vector<std::string> log;
  int anims = 0, commands = 0, frames = 0;
  std::vector<BattleSession::Request> effects;  // Anim::Move and Anim::Common
  // Answers one request; returns false when the battle is over.
  bool answer(BattleSession& s) {
    const BattleSession::Request& r = s.step();
    ++frames;
    switch (r.kind) {
      case BattleSession::Req::Message: log.emplace_back(s.text()); s.reply(0); break;
      case BattleSession::Req::Confirm: {
        const bool yes = std::strstr(s.text(), "Will you switch") ? switches : nickname && std::strstr(s.text(), "nickname");
        log.push_back(std::string(s.text()) + (yes ? " [yes]" : " [no]"));
        s.reply(yes);
        break;
      }
      case BattleSession::Req::Name: log.push_back(std::string("name ") + r.species); s.reply_text(nickname); break;
      case BattleSession::Req::DexEntry: log.emplace_back("dex page"); s.reply(0); break;
      case BattleSession::Req::Command: ++commands; s.reply(throw_balls ? 1 : 0); break;
      case BattleSession::Req::Fight: {
        battle::Battle& b = s.battle();
        int slot = -1;
        for (int i = 0; i < b.battlers[r.idx].move_count && slot < 0; ++i)
          if (b.can_choose_move(r.idx, i, false)) slot = i;
        s.reply(slot);
        break;
      }
      case BattleSession::Req::Choice:
        ++choices;
        log.push_back(std::string(s.text()) + " [" + r.options[team_full_choice] + "]");
        s.reply(team_full_choice);
        break;
      case BattleSession::Req::Target: {
        int pick = 0;
        while (!(r.targets >> pick & 1)) ++pick;
        s.reply(pick);
        break;
      }
      case BattleSession::Req::Party: {
        battle::Battle& b = s.battle();
        if (r.prompt) {
          const int pick = pick_member;
          pick_member = -1;  // cancel next time: the menu asks again
          s.reply(pick);
          break;
        }
        int pick = -1;
        for (int i = 0; i < b.party_size(r.idx) && pick < 0; ++i)
          if (b.able(b.party_of(r.idx)[i]) && !b.find_battler(i, r.idx)) pick = i;
        s.reply(pick);
        break;
      }
      case BattleSession::Req::Item: s.reply_item("POKEBALL"_h, 1); break;
      case BattleSession::Req::ForgetMove: s.reply(-1); break;
      case BattleSession::Req::Anim:
        ++anims;
        if (r.anim == BattleSession::Anim::Move || r.anim == BattleSession::Anim::Common) effects.push_back(r);
        s.reply(0);
        break;
      case BattleSession::Req::Done: return false;
      case BattleSession::Req::None: break;
    }
    return frames < 200000;
  }
  bool said(const char* prefix) const {
    for (const std::string& m : log)
      if (m.compare(0, std::strlen(prefix), prefix) == 0) return true;
    return false;
  }
};
}  // namespace

PIF_TEST(session_runs_a_wild_battle_and_catches) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load_fixture(bytes, pack)) return;
  static MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  Rng rng;
  Party party;
  Pokemon p, wild;
  PIF_EXPECT_EQ(create_pokemon(d, 2, 30, 1, rng, &p), true);
  party.add(p);
  PIF_EXPECT_EQ(create_pokemon(d, 1, 3, 0, rng, &wild), true);
  TestPeer peer;
  peer.party = &party;
  peer.balls = 200;
  int32_t money = 500;
  static BattleSession s;
  battle::BattleSetup setup;
  setup.data = &d;
  setup.peer = &peer;
  setup.party = party.mons;
  setup.party_count = party.count;
  setup.player_name = "Red";
  setup.money = &money;
  setup.foe = &wild;
  setup.foe_count = 1;
  setup.seed = 99;
  PIF_EXPECT_EQ(s.begin(setup), true);
  Player pl;
  pl.throw_balls = true;
  pl.nickname = "Sprout";
  while (pl.answer(s)) {}
  PIF_EXPECT_EQ(s.done(), true);
  PIF_EXPECT_EQ(pl.said("Oh! A wild"), true);
  PIF_EXPECT_EQ(s.decision(), 4);
  PIF_EXPECT_EQ(pl.said("Gotcha!"), true);
  PIF_EXPECT_EQ(pl.said("Would you like to give a nickname to Leafo? [yes]"), true);
  PIF_EXPECT_EQ(pl.said("name Leafo"), true);
  PIF_EXPECT_EQ(std::strcmp(party.mons[1].nickname, "Sprout"), 0);
  PIF_EXPECT_EQ(pl.said("Birdo has been added"), false);  // a party with room takes it silently
  PIF_EXPECT_EQ(peer.stored, 1);
  PIF_EXPECT_EQ(party.count, 2);
  PIF_EXPECT_EQ(party.mons[1].body, 1);
  PIF_EXPECT_EQ(peer.seen >= 1, true);
  PIF_EXPECT_EQ(peer.owned_n, 1);
  PIF_EXPECT_EQ(pl.said("Birdo") || pl.anims > 0, true);
  PIF_EXPECT_EQ(money, 500);  // no prize in wild battles
  // Sounds for the app: the wild Pokémon's cry, then the capture jingle.
  auto heard = [&](BattleSession::Sound k) {
    BattleSession::SoundEvent e;
    bool found = false;
    while (s.take_sound(&e)) found = found || e.kind == k;
    return found;
  };
  {
    BattleSession::SoundEvent e;
    PIF_EXPECT_EQ(s.take_sound(&e), true);
    PIF_EXPECT_EQ(e.kind == BattleSession::Sound::Cry && e.species == 1, true);
  }
  PIF_EXPECT_EQ(heard(BattleSession::Sound::Capture), true);
  // A second battle reuses the session (the catch, at full HP, fights).
  setup.party_count = party.count;
  wild.hp = 1;
  peer.seen = 0;
  PIF_EXPECT_EQ(s.begin(setup), true);
  Player again;
  again.throw_balls = false;
  while (again.answer(s)) {}
  PIF_EXPECT_EQ(s.done(), true);
  PIF_EXPECT_EQ(s.decision(), 1);
  PIF_EXPECT_EQ(peer.seen, 1);  // a wild Pokémon is seen without a catch
  PIF_EXPECT_EQ(heard(BattleSession::Sound::WildVictory), true);  // pbWildBattleSuccess
  PIF_EXPECT_EQ(again.effects.empty(), true);  // no screen for them (or switched off in Options)
  // With them on, each move that hits asks for its animation.
  wild.hp = 1;
  party.mons[0].hp = p.hp;
  s.animations = true;
  PIF_EXPECT_EQ(s.begin(setup), true);
  Player seen;
  while (seen.answer(s)) {}
  s.animations = false;
  PIF_EXPECT_EQ(s.decision(), 1);
  bool ours = false;
  for (const BattleSession::Request& r : seen.effects)
    ours = ours || (r.anim == BattleSession::Anim::Move && r.fx && r.fx_user == 0 && r.fx_target == 1 && r.fx_hit == 0);
  PIF_EXPECT_EQ(ours, true);
}

PIF_TEST(session_trainer_battle_pays_prize_money) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load_fixture(bytes, pack)) return;
  static MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  TrainerData td;
  td.load(pack.find(fourcc("TRNR")));
  TrainerInfo t;
  PIF_EXPECT_EQ(td.find(symbol_hash("LEADER_Rocky"), "Rocky", 1, &t), true);
  PIF_EXPECT_EQ(t.base_money, 100);
  PIF_EXPECT_EQ(std::strcmp(t.lose_text, "..."), 0);
  Rng rng;
  Pokemon foe[kPartySize];
  const int nf = build_trainer_party(d, t, nullptr, nullptr, 99, rng, foe);
  foe[0].hp = 1;  // the fixture's moves are weak: make the result certain
  Party party;
  Pokemon p;
  PIF_EXPECT_EQ(create_pokemon(d, 2, 40, 1, rng, &p), true);
  party.add(p);
  battle::Trainer tr;
  std::snprintf(tr.full_name, sizeof tr.full_name, "Gym Leader Rocky");
  std::snprintf(tr.lose_text, sizeof tr.lose_text, "I took you for granted!");
  tr.skill = t.skill;
  tr.base_money = t.base_money;
  TestPeer peer;
  peer.party = &party;
  int32_t money = 1000;
  static BattleSession s;
  battle::BattleSetup setup;
  setup.data = &d;
  setup.peer = &peer;
  setup.party = party.mons;
  setup.party_count = party.count;
  setup.player_name = "Red";
  setup.money = &money;
  setup.foe = foe;
  setup.foe_count = nf;
  setup.trainer = &tr;
  setup.seed = 5;
  PIF_EXPECT_EQ(s.begin(setup), true);
  Player pl;
  while (pl.answer(s)) {}
  PIF_EXPECT_EQ(s.decision(), 1);
  PIF_EXPECT_EQ(pl.said("You are challenged by Gym Leader Rocky!"), true);
  PIF_EXPECT_EQ(pl.said("You defeated Gym Leader Rocky!"), true);
  PIF_EXPECT_EQ(pl.said("I took you for granted!"), true);
  PIF_EXPECT_EQ(money, 1000 + 9 * 100);
  PIF_EXPECT_EQ(pl.said("You got $900 for winning!"), true);
  PIF_EXPECT_EQ(s.start_level(0), p.level);
}

// D-121: the switch prompt, the EXP of easy, and the level caps.
PIF_TEST(session_difficulty_and_battle_options) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load_fixture(bytes, pack)) return;
  static MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  Rng rng;
  Party start;
  Pokemon p;
  for (int i = 0; i < 2; ++i) {
    PIF_EXPECT_EQ(create_pokemon(d, 2, 40, 1, rng, &p), true);
    start.add(p);
  }
  Pokemon foe[2];
  for (Pokemon& f : foe) {
    PIF_EXPECT_EQ(create_pokemon(d, 1, 5, 0, rng, &f), true);
    f.hp = 1;
  }
  battle::Trainer tr;
  std::snprintf(tr.full_name, sizeof tr.full_name, "Lass Ann");
  Party party;
  static BattleSession s;
  battle::BattleSetup setup;
  setup.data = &d;
  setup.player_name = "Red";
  setup.foe_count = 2;
  setup.trainer = &tr;
  setup.seed = 5;
  const auto fight = [&](bool yes) {
    party = start;
    Pokemon foes[2] = {foe[0], foe[1]};
    TestPeer peer;
    peer.party = &party;
    int32_t money = 0;
    setup.peer = &peer;
    setup.party = party.mons;
    setup.party_count = 2;
    setup.money = &money;
    setup.foe = foes;
    Player pl;
    pl.switches = yes;
    PIF_EXPECT_EQ(s.begin(setup), true);
    while (pl.answer(s)) {}
    PIF_EXPECT_EQ(s.decision(), 1);
    return pl;
  };
  const char* named = "Lass Ann is about to send in Leafo. Will you switch your Pokémon?";
  Player pl = fight(false);
  PIF_EXPECT_EQ(pl.said(named), true);
  PIF_EXPECT_EQ(party.mons[0].exp > start.mons[0].exp, true);
  PIF_EXPECT_EQ(party.mons[1].exp, start.mons[1].exp);  // never took part
  const uint32_t full = party.mons[0].exp - start.mons[0].exp;
  pl = fight(true);  // the second one comes in and wins the second round
  PIF_EXPECT_EQ(party.mons[1].exp > start.mons[1].exp, true);
  setup.switch_style = false;
  pl = fight(true);
  PIF_EXPECT_EQ(pl.said("Lass Ann is about to"), false);
  setup.switch_style = true;
  setup.hard = true;
  pl = fight(false);
  PIF_EXPECT_EQ(pl.said("Lass Ann is about to send in a new Pokémon. Will you"), true);
  setup.hard = false;
  setup.easy = true;  // the whole party learns
  pl = fight(false);
  PIF_EXPECT_EQ(party.mons[1].exp > start.mons[1].exp, true);
  setup.easy = false;
  // Level 40 is over the cap without badges, if this pack has caps at all.
  if (d.level_cap(0) > 0 && d.level_cap(0) <= 40) {
    PIF_EXPECT_EQ(full > 0, true);
    setup.level_caps = true;
    pl = fight(false);
    PIF_EXPECT_EQ(party.mons[0].exp, start.mons[0].exp);
  }
}

PIF_TEST(session_loss_costs_money_unless_can_lose) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load_fixture(bytes, pack)) return;
  static MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  Rng rng;
  for (int can_lose = 0; can_lose < 2; ++can_lose) {
    Party party;
    Pokemon p, wild;
    PIF_EXPECT_EQ(create_pokemon(d, 1, 2, 1, rng, &p), true);
    PIF_EXPECT_EQ(create_pokemon(d, 3, 9, 0, rng, &wild), true);
    p.hp = 1;
    party.add(p);
    TestPeer peer;
    peer.party = &party;
    int32_t money = 3000;
    static BattleSession s;
    battle::BattleSetup setup;
    setup.data = &d;
    setup.peer = &peer;
    setup.party = party.mons;
    setup.party_count = party.count;
    setup.player_name = "Red";
    setup.money = &money;
    setup.badge_count = 1;
    setup.can_lose = can_lose != 0;
    setup.foe = &wild;
    setup.foe_count = 1;
    setup.seed = 3;
    PIF_EXPECT_EQ(s.begin(setup), true);
    Player pl;
    while (pl.answer(s)) {}
    PIF_EXPECT_EQ(s.decision(), 2);
    PIF_EXPECT_EQ(money, 3000 - 2 * 16);  // max level x 16 with one badge
    PIF_EXPECT_EQ(pl.said("You panicked and dropped $32..."), true);
    PIF_EXPECT_EQ(pl.said("You blacked out!"), can_lose == 0);
  }
}

// IF's "Your team is full!" menu: "Store to PC" sends the catch to the PC;
// "Add to your party" with a cancelled pick asks again, then a pick swaps.
PIF_TEST(session_team_full_menu_stores_or_swaps) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load_fixture(bytes, pack)) return;
  static MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  for (int mode = 0; mode < 3; ++mode) {  // 2: Pinkan Island, which has no PC
    Rng rng;
    Party party;
    Pokemon p, wild;
    PIF_EXPECT_EQ(create_pokemon(d, 2, 10, 1, rng, &p), true);
    for (int i = 0; i < 6; ++i) party.add(p);
    PIF_EXPECT_EQ(create_pokemon(d, 1, 2, 0, rng, &wild), true);
    wild.hp = 1;
    TestPeer peer;
    peer.party = &party;
    peer.balls = 200;
    peer.island = mode == 2;
    int32_t money = 0;
    static BattleSession s;
    battle::BattleSetup setup;
    setup.data = &d;
    setup.peer = &peer;
    setup.party = party.mons;
    setup.party_count = party.count;
    setup.money = &money;
    setup.foe = &wild;
    setup.foe_count = 1;
    setup.seed = 7;
    PIF_EXPECT_EQ(s.begin(setup), true);
    Player pl;
    pl.throw_balls = true;
    pl.team_full_choice = mode == 0 ? 1 : 0;
    pl.pick_member = mode == 0 ? -1 : 3;
    // mode 1: the first pick is 3; mode 1 never cancels, so one menu.
    while (pl.answer(s)) {}
    PIF_EXPECT_EQ(s.decision(), 4);
    if (mode == 2) {
      PIF_EXPECT_EQ(pl.said("Your team is full! [Release a party member]"), true);
      PIF_EXPECT_EQ(peer.released == 1 && peer.swaps == 0 && !peer.pc.exists(), true);
      PIF_EXPECT_EQ(party.mons[3].body, 1);
      continue;
    }
    PIF_EXPECT_EQ(pl.said("Your team is full! [Store to PC]") || pl.said("Your team is full! [Add to your party]"), true);
    if (mode == 0) {
      PIF_EXPECT_EQ(peer.swaps, 0);
      PIF_EXPECT_EQ(peer.pc.body, 1);
      PIF_EXPECT_EQ(pl.said("It was stored in box"), true);
    } else {
      PIF_EXPECT_EQ(peer.swaps, 1);
      PIF_EXPECT_EQ(party.mons[3].body, 1);
      PIF_EXPECT_EQ(peer.pc.body, 2);
      PIF_EXPECT_EQ(pl.said("It was stored in box"), false);
    }
    PIF_EXPECT_EQ(pl.choices, 1);
  }
}

// PokeBattle_SafariZone: balls run out (2), someone leaves (3) or a catch (4);
// the player's Pokémon stay out of it and earn nothing.
PIF_TEST(session_safari_battle) {
  static std::vector<uint8_t> bytes;
  PackView pack;
  if (!load_fixture(bytes, pack)) return;
  static MonData d;
  PIF_EXPECT_EQ(d.load(pack), true);
  Rng rng;
  static BattleSession s;
  int ends[6] = {};
  for (uint32_t seed = 1; seed <= 60; ++seed) {
    Party party;
    Pokemon p, wild;
    PIF_EXPECT_EQ(create_pokemon(d, 2, 30, 1, rng, &p), true);
    party.add(p);
    PIF_EXPECT_EQ(create_pokemon(d, 1, 20, 0, rng, &wild), true);
    TestPeer peer;
    peer.party = &party;
    battle::BattleSetup setup;
    setup.data = &d;
    setup.peer = &peer;
    setup.party = party.mons;
    setup.party_count = party.count;
    setup.player_name = "Red";
    setup.foe = &wild;
    setup.foe_count = 1;
    setup.seed = seed;
    setup.safari_balls = 2;
    PIF_EXPECT_EQ(s.begin(setup), true);
    Player pl;  // Command 0 = Safari Ball
    while (pl.answer(s)) {}
    PIF_EXPECT_EQ(s.done(), true);
    const int dec = s.decision();
    PIF_EXPECT_EQ(dec >= 2 && dec <= 4, true);
    ++ends[dec];
    PIF_EXPECT_EQ(s.battle().safari_balls, 2 - pl.commands);
    PIF_EXPECT_EQ(pl.said("Go!"), false);
    PIF_EXPECT_EQ(party.mons[0].exp, p.exp);
    if (dec == 2) PIF_EXPECT_EQ(pl.said("PA: You have no Safari Balls left!"), true);
    if (dec == 4) PIF_EXPECT_EQ(party.count, 2);
  }
  PIF_EXPECT_EQ(ends[2] > 0 && ends[3] > 0 && ends[4] > 0, true);
}
