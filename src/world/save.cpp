#include "core/symbol.h"
#include "world/save.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <new>

#include "core/bytes.h"
#include "core/crc32.h"
#include "core/serial.h"
#include "platform/file.h"

namespace pif::world {

namespace {
constexpr uint32_t kMagic = fourcc("PIFS");
constexpr size_t kHeader = 16;  // magic, u16 version, u16 0, u32 payload size, u32 crc

void write_pokemon(ByteWriter& w, const mon::Pokemon& p) {
  w.u16(p.body);
  w.u16(p.head);
  w.u8(p.level);
  w.u8(p.nature);
  w.u8(static_cast<uint8_t>(p.gender | p.hidden_power << 2 | (p.egg() ? 0x80 : 0)));  // 0 before D-084; bit 7: D-089
  w.u8(p.happiness);
  w.u32(p.exp);
  w.u32(p.personal_id);
  w.u32(p.owner_id);
  w.bytes(p.iv, mon::kStatCount);
  w.bytes(p.ev, mon::kStatCount);
  w.u16(p.ability);
  w.u8(p.ability_index);
  // bits 1, 2: the halves (D-115); bit 6: learned moves (D-117); bit 7: D-101
  w.u8(static_cast<uint8_t>(p.shiny | (p.learned_n ? 0x40 : 0) | (p.sprite ? 0x80 : 0)));
  for (int i = 0; i < mon::kMaxMoves; ++i) w.u16(p.moves[i]);
  w.bytes(p.pp, mon::kMaxMoves);
  w.bytes(p.pp_ups, mon::kMaxMoves);
  w.u16(p.hp);
  for (int i = 0; i < mon::kStatCount; ++i) w.u16(p.stats[i]);
  w.u8(static_cast<uint8_t>(p.status));
  w.u8(p.status_count);
  w.u16(p.item);
  w.u16(p.obtain_map);
  w.u8(p.obtain_level);
  w.u8(p.ball);
  w.u32(p.body_exp);
  w.u32(p.head_exp);
  w.str(p.nickname, mon::kNicknameBytes);
  if (p.egg()) w.u16(p.egg_steps);
  if (p.sprite) w.u8(p.sprite);
  if (p.learned_n) {
    w.u8(p.learned_n);
    for (int i = 0; i < p.learned_n; ++i) w.u16(p.learned[i]);
  }
}

void read_pokemon(ByteReader& r, mon::Pokemon* p) {
  p->body = static_cast<uint16_t>(r.u16());
  p->head = static_cast<uint16_t>(r.u16());
  p->level = static_cast<uint8_t>(r.u8());
  p->nature = static_cast<uint8_t>(r.u8());
  const uint32_t gender = r.u8();
  p->gender = static_cast<uint8_t>(gender & 3);
  p->hidden_power = static_cast<uint8_t>(gender >> 2 & 31);
  p->happiness = static_cast<uint8_t>(r.u8());
  p->exp = r.u32();
  p->personal_id = r.u32();
  p->owner_id = r.u32();
  r.bytes(p->iv, mon::kStatCount);
  r.bytes(p->ev, mon::kStatCount);
  p->ability = static_cast<uint16_t>(r.u16());
  p->ability_index = static_cast<uint8_t>(r.u8());
  const uint32_t shiny = r.u8();
  p->shiny = static_cast<uint8_t>(shiny & 1 ? shiny & (mon::kShiny | mon::kShinyBody | mon::kShinyHead) : 0);
  for (int i = 0; i < mon::kMaxMoves; ++i) p->moves[i] = static_cast<uint16_t>(r.u16());
  r.bytes(p->pp, mon::kMaxMoves);
  r.bytes(p->pp_ups, mon::kMaxMoves);
  p->hp = static_cast<uint16_t>(r.u16());
  for (int i = 0; i < mon::kStatCount; ++i) p->stats[i] = static_cast<uint16_t>(r.u16());
  const uint32_t st = r.u8();
  p->status = st <= static_cast<uint32_t>(mon::Status::Frozen) ? static_cast<mon::Status>(st) : mon::Status::None;
  p->status_count = static_cast<uint8_t>(r.u8());
  p->item = static_cast<uint16_t>(r.u16());
  p->obtain_map = static_cast<uint16_t>(r.u16());
  p->obtain_level = static_cast<uint8_t>(r.u8());
  p->ball = static_cast<uint8_t>(r.u8());
  p->body_exp = r.u32();
  p->head_exp = r.u32();
  r.str(p->nickname, mon::kNicknameBytes);
  p->egg_steps = gender & 0x80 ? static_cast<uint16_t>(r.u16()) : 0;
  p->sprite = shiny & 0x80 ? static_cast<uint8_t>(r.u8()) : 0;
  p->learned_n = 0;
  for (int n = shiny & 0x40 ? static_cast<int>(r.u8()) : 0; n > 0; --n) mon::add_learned_move(p, static_cast<uint16_t>(r.u16()));
}

// Sections are begun with begin() and closed with end(), which patches the size.
struct Section {
  ByteWriter& w;
  size_t at;
  Section(ByteWriter& wr, const char (&tag)[5]) : w(wr), at(0) {
    w.u32(fourcc(tag));
    at = w.size();
    w.u32(0);
  }
  ~Section() { w.patch32(at, static_cast<uint32_t>(w.size() - at - 4)); }
};
}  // namespace

// Friend of GameState: reads and writes its private tables.
struct SaveCodec {
  static void write(ByteWriter& w, const GameState& gs, const SaveSpot& spot) {
    {
      Section s(w, "PLAY");
      w.str(gs.player_name, GameState::kNameLen);
      w.i32(gs.player_character);
      w.i32(gs.money);
      w.u32(gs.trainer_id);
      w.u32(gs.mon_rng.state);
      w.u16(gs.badges);
      w.u8((gs.has_pokedex ? 1 : 0) | (gs.running_shoes ? 2 : 0) | (gs.menu_disabled ? 4 : 0) | (gs.flash_used ? 8 : 0));
      w.u32(gs.play_seconds);
      w.i32(gs.center_map);
      w.i32(gs.center_x);
      w.i32(gs.center_y);
      w.i32(gs.center_dir);
      w.i32(spot.map_id);
      w.i32(spot.x);
      w.i32(spot.y);
      w.i32(spot.dir);
    }
    {
      Section s(w, "LOCN");
      w.str(spot.map_name, sizeof spot.map_name);
    }
    {
      Section s(w, "OUT3");
      w.u32(gs.clothes);
      w.u32(gs.hat);
      w.u32(gs.hat2);
      w.u32(gs.hair);
      w.u8(gs.hair_version);
      w.u8(gs.skin);
      w.u16(static_cast<uint16_t>(gs.hair_dye));
      w.u16(static_cast<uint32_t>(gs.outfit_count));
      for (int i = 0; i < gs.outfit_count; ++i) {
        w.u32(gs.outfits[i]);
        w.u16(static_cast<uint16_t>(gs.dyes[i]));
      }
      for (const GameState::Outfit* o : {&gs.favorite, &gs.before_change})
        for (uint32_t id : {o->clothes, o->hat, o->hat2}) w.u32(id);
    }
    {
      Section s(w, "SWCH");
      for (uint32_t v : gs.switches_) w.u32(v);
    }
    {
      Section s(w, "VARS");
      // Number variables (non-zero ones only), then text variables.
      int n = 0;
      for (int i = 1; i < GameState::kVariables; ++i) n += gs.vars_[i] != 0 && gs.var_str_[i] == 0;
      w.u16(static_cast<uint32_t>(n));
      for (int i = 1; i < GameState::kVariables; ++i)
        if (gs.vars_[i] != 0 && gs.var_str_[i] == 0) {
          w.u16(static_cast<uint32_t>(i));
          w.i32(gs.vars_[i]);
        }
      w.u16(0);  // text variables as char[48], before they had their own section
    }
    {
      Section s(w, "TEXT");
      int n = 0;
      for (int i = 1; i < GameState::kVariables; ++i) n += gs.var_str_[i] != 0;
      w.u16(static_cast<uint32_t>(n));
      for (int i = 1; i < GameState::kVariables; ++i)
        if (gs.var_str_[i] != 0) {
          const char* text = gs.str_text_[gs.var_str_[i] - 1];
          const size_t len = std::strlen(text);
          w.u16(static_cast<uint32_t>(i));
          w.u8(static_cast<uint32_t>(len));
          for (size_t c = 0; c < len; ++c) w.u8(static_cast<uint8_t>(text[c]));
        }
    }
    {
      Section s(w, "CARE");
      for (const GameState::DayCareSlot& slot : gs.daycare) {
        w.u8(slot.mon.exists());
        if (!slot.mon.exists()) continue;
        w.u8(slot.start_level);
        write_pokemon(w, slot.mon);
      }
    }
    {
      Section s(w, "DEGG");
      w.u8(gs.daycare_egg);
      w.u16(static_cast<uint32_t>(gs.daycare_steps));
    }
    {
      Section s(w, "HIDN");
      w.u16(static_cast<uint32_t>(gs.hidden_map_steps));
      for (uint8_t b : gs.visited) w.u8(b);
    }
    if (gs.town_x >= 0) {
      Section s(w, "TOWN");
      w.u8(static_cast<uint32_t>(gs.town_x));
      w.u8(static_cast<uint32_t>(gs.town_y));
    }
    if (gs.pictures.at(0).number) {
      Section s(w, "PICS");
      for (int i = 0; i < Pictures::kMax; ++i) {
        const EventPicture& p = gs.pictures.at(i);
        w.u8(p.number);
        if (!p.number) break;
        w.u32(p.name);
        w.u8(p.centred);
        for (float v : {p.to_x, p.to_y, p.to_zoom_x, p.to_zoom_y, p.to_opacity}) w.i32(static_cast<int32_t>(v));
        w.i32(p.spin);
      }
    }
    {
      Section s(w, "ROAM");
      w.u8(static_cast<uint32_t>(gs.weather));
      w.u8(gs.weather_power);
      w.u8(gs.roamed_already);
      for (const GameState::Roamer& r : gs.roamers) {
        w.u16(r.map);
        w.u8(static_cast<uint32_t>(r.state));
        if (r.state == GameState::RoamerState::Met) write_pokemon(w, r.mon);
      }
    }
    {
      Section s(w, "DOOR");
      for (int i = 0; i < GameState::kEusineDoor; ++i) {
        w.u8(gs.door_mons[i].exists());
        if (gs.door_mons[i].exists()) write_pokemon(w, gs.door_mons[i]);
      }
    }
    if (gs.door_mons[GameState::kEusineDoor].exists()) {
      Section s(w, "EUSI");
      write_pokemon(w, gs.door_mons[GameState::kEusineDoor]);
    }
    if (gs.trip_party_kept || gs.trip_bag_kept) {
      Section s(w, "TRIP");
      w.u8((gs.trip_party_kept ? 1 : 0) | (gs.trip_bag_kept ? 2 : 0));
      w.u8(static_cast<uint32_t>(gs.trip_party.count));
      for (int i = 0; i < gs.trip_party.count; ++i) write_pokemon(w, gs.trip_party.mons[i]);
      w.u16(static_cast<uint32_t>(gs.trip_n_));
      for (int i = 0; i < gs.trip_n_; ++i) {
        w.u32(gs.trip_item_[i]);
        w.u16(gs.trip_qty_[i]);
      }
    }
    if (gs.partner.type) {
      Section s(w, "PRTN");
      w.u32(gs.partner.type);
      w.str(gs.partner.name, sizeof gs.partner.name);
      w.i32(gs.partner.version);
      w.u8(static_cast<uint32_t>(gs.partner.party.count));
      for (int i = 0; i < gs.partner.party.count; ++i) write_pokemon(w, gs.partner.party.mons[i]);
    }
    if (gs.registered_count > 0) {
      Section s(w, "REGI");
      w.u8(static_cast<uint32_t>(gs.registered_count));
      for (int i = 0; i < gs.registered_count; ++i) w.u32(gs.registered[i]);
    }
    if (gs.follower_count > 0) {
      Section s(w, "FOLW");
      w.u8(static_cast<uint32_t>(gs.follower_count));
      for (int i = 0; i < gs.follower_count; ++i) {
        const GameState::Follower& f = gs.followers[i];
        w.u16(static_cast<uint32_t>(f.map));
        w.u16(static_cast<uint32_t>(f.event));
        w.u32(f.name);
        w.u16(static_cast<uint32_t>(f.common_event));
        w.u32(f.picture);
        w.u8(f.frame_w);
        w.u8(f.frame_h);
        w.u8(f.dir);
        w.i32(f.at_map);
        w.i32(f.x);
        w.i32(f.y);
      }
    }
    {
      Section s(w, "FELD");
      w.u16(static_cast<uint32_t>(gs.repel));
      w.u8((gs.black_flute ? 1 : 0) | (gs.white_flute ? 2 : 0) | (gs.strength_used ? 4 : 0) | (gs.surfing ? 8 : 0) |
           (gs.bicycle ? 16 : 0) | (gs.bridge ? 32 : 0) | (gs.diving ? 64 : 0));
      w.u8(gs.surf_shape);
      w.i32(gs.escape_map);
      w.i32(gs.escape_x);
      w.i32(gs.escape_y);
      w.i32(gs.escape_dir);
    }
    {
      Section s(w, "QUES");
      w.u16(gs.quest_rewards);
      w.u16(static_cast<uint32_t>(gs.quest_count));
      for (int i = 0; i < gs.quest_count; ++i) {
        w.u32(gs.quests[i].id);
        w.u8(gs.quests[i].done);
      }
    }
    {
      Section s(w, "LRND");  // the Pokémon have their learned moves
    }
    {
      Section s(w, "CHAL");
      const GameState::Challenge& c = gs.challenge;
      w.u8(gs.lowest_difficulty);
      w.u8((c.level_caps ? 1 : 0) | (c.set_style ? 2 : 0) | (c.no_reviving ? 4 : 0) | (c.no_heals_battle ? 8 : 0) |
           (c.no_heals_field ? 16 : 0));
    }
    {
      Section s(w, "MODE");
      w.u8(gs.new_game_plus ? 1 : 0);
      w.u8(Modes::kSeeds);
      for (uint32_t seed : gs.modes.seed) w.u32(seed);
    }
    {
      Section s(w, "COIN");
      w.i32(gs.coins);
    }
    if (gs.safari_map) {
      Section s(w, "SAFA");
      w.i32(gs.safari_map);
      w.i32(gs.safari_balls);
      w.i32(gs.safari_steps);
    }
    if (gs.kept.exists()) {
      Section s(w, "KEPT");
      write_pokemon(w, gs.kept);
    }
    {
      Section s(w, "SELF");
      int n = 0;
      for (int i = 0; i < GameState::kSelfSwitchSlots; ++i) n += gs.self_keys_[i] != 0;
      w.u16(static_cast<uint32_t>(n));
      for (int i = 0; i < GameState::kSelfSwitchSlots; ++i)
        if (gs.self_keys_[i] != 0) {
          w.u32(gs.self_keys_[i]);
          w.u8(gs.self_on_[i]);
        }
    }
    {
      Section s(w, "TIME");
      int n = 0;
      for (int i = 0; i < GameState::kEventTimes; ++i) n += gs.time_keys_[i] != 0;
      w.u16(static_cast<uint32_t>(n));
      for (int i = 0; i < GameState::kEventTimes; ++i)
        if (gs.time_keys_[i] != 0) {
          w.u32(gs.time_keys_[i]);
          w.i64(gs.time_vals_[i]);
        }
    }
    {
      Section s(w, "BAG ");
      w.u16(static_cast<uint32_t>(gs.bag_n_));
      for (int i = 0; i < gs.bag_n_; ++i) {
        w.u32(gs.bag_item_[i]);
        w.u16(gs.bag_qty_[i]);
      }
    }
    if (gs.gallery.art[0][0]) {
      Section s(w, "GALR");
      for (const auto& a : gs.gallery.art) {
        w.u16(a[0]);
        w.u16(a[1]);
      }
      for (uint8_t f : gs.gallery.flags) w.u8(f);
    }
    {
      Section s(w, "CARD");
      w.u32(gs.card);
      w.u16(static_cast<uint32_t>(gs.card_count));
      for (int i = 0; i < gs.card_count; ++i) w.u32(gs.cards[i]);
    }
    {
      const GameState::Frontier& f = gs.frontier;
      bool any = f.in_progress;
      for (const auto& r : f.records) any |= r.current || r.previous || r.best;
      if (any) {
        Section s(w, "BTFR");
        w.u8(GameState::Frontier::kKinds);
        for (const auto& r : f.records) {
          w.u16(r.current);
          w.u16(r.previous);
          w.u16(r.best);
        }
        w.u8(static_cast<uint32_t>((f.in_progress ? 1 : 0) | (f.resting ? 2 : 0)));
        if (f.in_progress) {
          w.u8(static_cast<uint32_t>(f.kind + 1));
          w.u8(f.decision);
          w.u8(f.battle);
          w.u16(f.wins);
          w.u16(f.swaps);
          for (uint16_t t : f.trainers) w.u16(t);
          for (int v : {f.map, f.x, f.y}) w.u16(static_cast<uint32_t>(v));
          for (const mon::Party* p : {&f.own, &f.foe, &f.last_foe}) {
            w.u8(static_cast<uint32_t>(p->count));
            for (int i = 0; i < p->count; ++i) write_pokemon(w, p->mons[i]);
          }
        }
      }
    }
    {
      Section s(w, "PRTY");
      w.u8(static_cast<uint32_t>(gs.party.count));
      for (int i = 0; i < gs.party.count; ++i) write_pokemon(w, gs.party.mons[i]);
    }
    {
      Section s(w, "PCBX");
      int n = 0;
      for (const mon::Pokemon& p : gs.pc) n += p.exists();
      w.u16(static_cast<uint32_t>(n));
      for (int i = 0; i < GameState::kBoxSize * GameState::kBoxes; ++i)
        if (gs.pc[i].exists()) {
          w.u16(static_cast<uint32_t>(i));
          write_pokemon(w, gs.pc[i]);
        }
    }
    {
      Section s(w, "BOXN");
      w.u8(gs.current_box);
      int n = 0;
      for (const auto& name : gs.box_names) n += name[0] != 0;
      w.u8(static_cast<uint32_t>(n));
      for (int i = 0; i < GameState::kBoxes; ++i)
        if (gs.box_names[i][0]) {
          w.u8(static_cast<uint32_t>(i));
          w.str(gs.box_names[i], GameState::kBoxNameBytes);
        }
    }
    {
      Section s(w, "WALL");
      w.u8(GameState::kBoxes);
      for (uint8_t b : gs.box_papers) w.u8(b);
      w.u8(static_cast<uint32_t>(sizeof gs.papers_won));
      for (uint8_t b : gs.papers_won) w.u8(b);
    }
    {
      Section s(w, "PCIT");
      w.u16(static_cast<uint32_t>(gs.stored_count));
      for (int i = 0; i < gs.stored_count; ++i) {
        w.u32(gs.stored[i].item);
        w.u16(gs.stored[i].quantity);
      }
    }
    {
      // What the records above have no room for: how each Pokémon came to the
      // player, and its hat. After every section that holds one.
      Section s(w, "MEMO");
      const auto has = [](const mon::Pokemon& p) {
        return p.exists() && (p.memo.received || p.memo.method || p.memo.hatched_map || p.memo.day_care || p.hat.id);
      };
      int n = 0;
      auto& all = const_cast<GameState&>(gs);  // each_place is for both ways
      all.each_place([&](int, const mon::Pokemon& p) { n += has(p); });
      w.u16(static_cast<uint32_t>(n));
      all.each_place([&](int place, const mon::Pokemon& p) {
        if (!has(p)) return;
        w.u16(static_cast<uint32_t>(place));
        w.u32(p.memo.received);
        w.u8((p.memo.method & 7) | (p.memo.day_care ? 8 : 0) | (p.memo.hatched_map ? 16 : 0) | (p.hat.id ? 32 : 0));
        if (p.memo.hatched_map) {
          w.u16(p.memo.hatched_map);
          w.u32(p.memo.hatched);
        }
        if (p.hat.id) {
          w.u32(p.hat.id);
          w.u8(static_cast<uint8_t>(p.hat.x));
          w.u8(static_cast<uint8_t>(p.hat.y));
          w.u8((p.hat.flip_x ? 1 : 0) | (p.hat.flip_y ? 2 : 0));
        }
      });
    }
    {
      // Pokédex: the set bits only (a few hundred at most).
      Section s(w, "DEX ");
      for (const uint32_t* set : {gs.dex_seen_, gs.dex_owned_}) {
        int n = 0;
        for (uint32_t i = 0; i < GameState::kDexIds; ++i) n += (set[i >> 5] >> (i & 31)) & 1;
        w.u32(static_cast<uint32_t>(n));
        for (uint32_t i = 0; i < GameState::kDexIds; ++i)
          if ((set[i >> 5] >> (i & 31)) & 1) w.u32(i);
      }
    }
  }

  static bool read(ByteReader& all, GameState& gs, SaveSpot& spot) {
    bool old_look = false;
    while (all.left() >= 8) {
      const uint32_t tag = all.u32(), len = all.u32();
      if (len > all.left()) return false;
      ByteReader r(all.here(), len);
      all.skip(len);
      if (tag == fourcc("PLAY")) {
        r.str(gs.player_name, GameState::kNameLen);
        gs.player_character = r.i32();
        gs.money = r.i32();
        gs.trainer_id = r.u32();
        gs.mon_rng.state = r.u32();
        gs.badges = static_cast<uint16_t>(r.u16());
        const uint32_t f = r.u8();
        gs.has_pokedex = f & 1;
        gs.running_shoes = f & 2;
        gs.menu_disabled = f & 4;
        gs.flash_used = f & 8;
        gs.play_seconds = r.u32();
        gs.center_map = r.i32();
        gs.center_x = r.i32();
        gs.center_y = r.i32();
        gs.center_dir = r.i32();
        spot.map_id = r.i32();
        spot.x = r.i32();
        spot.y = r.i32();
        spot.dir = r.i32();
      } else if (tag == fourcc("LOCN")) {
        r.str(spot.map_name, sizeof spot.map_name);
      } else if (tag == fourcc("OUTF")) {
        // Saves from before hats: 0 red, 1 leaf, 2 pikajamas, 0xFF default,
        // then a bit per owned clothes.
        const uint32_t old[3] = {symbol_hash("red"), symbol_hash("leaf"), symbol_hash("pikajamas")};
        const uint32_t worn = r.u8(), owned = r.u8();
        gs.clothes = worn < 3 ? old[worn] : 0;
        for (int i = 0; i < 3; ++i)
          if (owned >> i & 1) gs.add_outfit(old[i]);
        old_look = true;
      } else if (tag == fourcc("OUT2")) {
        gs.clothes = r.u32();
        gs.hat = r.u32();
        for (int n = static_cast<int>(r.u16()); n > 0 && r.ok(); --n) gs.add_outfit(r.u32());
        old_look = true;
      } else if (tag == fourcc("OUT3")) {
        gs.clothes = r.u32();
        gs.hat = r.u32();
        gs.hat2 = r.u32();
        gs.hair = r.u32();
        gs.hair_version = static_cast<uint8_t>(r.u8());
        gs.skin = static_cast<uint8_t>(r.u8());
        gs.hair_dye = static_cast<int16_t>(r.u16());
        for (int n = static_cast<int>(r.u16()); n > 0 && r.ok(); --n) {
          const uint32_t key = r.u32();
          gs.set_dye(key, static_cast<int16_t>(r.u16()));
        }
        for (GameState::Outfit* o : {&gs.favorite, &gs.before_change})
          for (uint32_t* id : {&o->clothes, &o->hat, &o->hat2}) *id = r.u32();
      } else if (tag == fourcc("SWCH")) {
        for (uint32_t& v : gs.switches_) v = r.u32();
      } else if (tag == fourcc("VARS")) {
        for (int n = static_cast<int>(r.u16()); n > 0 && r.ok(); --n) {
          const int id = static_cast<int>(r.u16());
          gs.set_variable(id, r.i32());
        }
        for (int n = static_cast<int>(r.u16()); n > 0 && r.ok(); --n) {
          const int id = static_cast<int>(r.u16());
          char text[48];
          r.str(text, sizeof text);
          gs.set_variable_str(id, text);
        }
      } else if (tag == fourcc("TEXT")) {
        for (int n = static_cast<int>(r.u16()); n > 0 && r.ok(); --n) {
          const int id = static_cast<int>(r.u16());
          char text[256];
          const int len = static_cast<int>(r.u8());
          for (int c = 0; c < len; ++c) text[c] = static_cast<char>(r.u8());
          text[len] = 0;
          gs.set_variable_str(id, text);
        }
      } else if (tag == fourcc("LRND")) {
        gs.moves_kept = true;
      } else if (tag == fourcc("CHAL")) {
        const uint32_t lowest = r.u8(), f = r.u8();
        gs.lowest_difficulty = static_cast<uint8_t>(lowest <= 2 ? lowest : 1);
        gs.challenge.level_caps = f & 1;
        gs.challenge.set_style = f & 2;
        gs.challenge.no_reviving = f & 4;
        gs.challenge.no_heals_battle = f & 8;
        gs.challenge.no_heals_field = f & 16;
      } else if (tag == fourcc("MODE")) {
        gs.new_game_plus = r.u8() & 1;
        const uint32_t n = r.u8();
        for (uint32_t i = 0; i < n && r.ok(); ++i)
          if (const uint32_t seed = r.u32(); i < Modes::kSeeds) gs.modes.seed[i] = seed;
      } else if (tag == fourcc("COIN")) {
        gs.coins = r.i32();
      } else if (tag == fourcc("SAFA")) {
        gs.safari_map = r.i32();
        gs.safari_balls = r.i32();
        gs.safari_steps = r.i32();
      } else if (tag == fourcc("DOOR")) {
        for (int i = 0; i < GameState::kEusineDoor; ++i)
          if (r.u8()) read_pokemon(r, &gs.door_mons[i]);
      } else if (tag == fourcc("EUSI")) {
        read_pokemon(r, &gs.door_mons[GameState::kEusineDoor]);
      } else if (tag == fourcc("TRIP")) {
        const uint32_t f = r.u8();
        gs.trip_party_kept = f & 1;
        gs.trip_bag_kept = f & 2;
        for (int n = static_cast<int>(r.u8()); n > 0 && r.ok(); --n) {
          mon::Pokemon p;
          read_pokemon(r, &p);
          gs.trip_party.add(p);
        }
        for (int n = static_cast<int>(r.u16()); n > 0 && r.ok(); --n) {
          const uint32_t item = r.u32();
          const uint16_t qty = static_cast<uint16_t>(r.u16());
          if (gs.trip_n_ >= GameState::kBagSlots) continue;
          gs.trip_item_[gs.trip_n_] = item;
          gs.trip_qty_[gs.trip_n_++] = qty;
        }
      } else if (tag == fourcc("PRTN")) {
        gs.partner.type = r.u32();
        r.str(gs.partner.name, sizeof gs.partner.name);
        gs.partner.version = r.i32();
        for (int n = static_cast<int>(r.u8()); n > 0 && r.ok(); --n) {
          mon::Pokemon p;
          read_pokemon(r, &p);
          gs.partner.party.add(p);
        }
      } else if (tag == fourcc("REGI")) {
        for (int n = static_cast<int>(r.u8()); n > 0 && r.ok(); --n)
          if (const uint32_t item = r.u32(); r.ok()) gs.set_registered(item, true);
      } else if (tag == fourcc("FOLW")) {
        for (int n = static_cast<int>(r.u8()); n > 0 && r.ok() && gs.follower_count < GameState::kFollowers; --n) {
          GameState::Follower f;
          f.map = static_cast<int>(r.u16());
          f.event = static_cast<int>(r.u16());
          f.name = r.u32();
          f.common_event = static_cast<int>(r.u16());
          f.picture = r.u32();
          f.frame_w = static_cast<uint8_t>(r.u8());
          f.frame_h = static_cast<uint8_t>(r.u8());
          f.dir = static_cast<uint8_t>(r.u8());
          f.at_map = r.i32();
          f.x = r.i32();
          f.y = r.i32();
          if (f.dir != 2 && f.dir != 4 && f.dir != 6 && f.dir != 8) f.dir = 2;
          if (r.ok()) gs.followers[gs.follower_count++] = f;
        }
      } else if (tag == fourcc("CARE")) {
        for (GameState::DayCareSlot& slot : gs.daycare) {
          if (!r.u8()) continue;
          slot.start_level = static_cast<uint8_t>(r.u8());
          read_pokemon(r, &slot.mon);
        }
      } else if (tag == fourcc("DEGG")) {
        gs.daycare_egg = r.u8() != 0;
        gs.daycare_steps = static_cast<int>(r.u16());
      } else if (tag == fourcc("HIDN")) {
        gs.hidden_map_steps = static_cast<int>(r.u16());
        for (uint8_t& b : gs.visited) b = static_cast<uint8_t>(r.u8());
      } else if (tag == fourcc("TOWN")) {
        gs.town_x = static_cast<int>(r.u8());
        gs.town_y = static_cast<int>(r.u8());
      } else if (tag == fourcc("PICS")) {
        for (int i = 0; i < Pictures::kMax && r.ok(); ++i) {
          const int number = static_cast<int>(r.u8());
          if (!number) break;
          const uint32_t name = r.u32();
          Pictures::Place at;
          at.centred = r.u8() != 0;
          for (int* v : {&at.x, &at.y, &at.zoom_x, &at.zoom_y, &at.opacity}) *v = r.i32();
          gs.pictures.show(number, name, at);
          gs.pictures.rotate(number, r.i32());
        }
      } else if (tag == fourcc("ROAM")) {
        const uint32_t weather = r.u8();
        gs.weather = weather < kWeatherCount ? static_cast<Weather>(weather) : Weather::None;
        gs.weather_power = static_cast<uint8_t>(r.u8());
        gs.roamed_already = r.u8() != 0;
        for (GameState::Roamer& m : gs.roamers) {
          m.map = static_cast<uint16_t>(r.u16());
          const uint32_t state = r.u8();
          m.state = state <= 2 ? static_cast<GameState::RoamerState>(state) : GameState::RoamerState::Unmet;
          if (m.state == GameState::RoamerState::Met) read_pokemon(r, &m.mon);
        }
      } else if (tag == fourcc("FELD")) {
        gs.repel = static_cast<int>(r.u16());
        const uint32_t f = r.u8();
        gs.black_flute = f & 1;
        gs.white_flute = f & 2;
        gs.strength_used = f & 4;
        gs.surfing = f & 8;
        gs.bicycle = f & 16;
        gs.bridge = f & 32 ? 2 : 0;
        gs.diving = f & 64;
        gs.surf_shape = static_cast<uint8_t>(r.u8());
        gs.escape_map = r.i32();
        gs.escape_x = r.i32();
        gs.escape_y = r.i32();
        gs.escape_dir = r.i32();
      } else if (tag == fourcc("QUES")) {
        gs.quest_rewards = static_cast<uint16_t>(r.u16());
        for (int n = static_cast<int>(r.u16()); n > 0 && r.ok(); --n) {
          const uint32_t id = r.u32();
          const bool done = r.u8() != 0;
          if (gs.quest_count < GameState::kQuests) gs.quests[gs.quest_count++] = {id, done};
        }
      } else if (tag == fourcc("KEPT")) {
        read_pokemon(r, &gs.kept);
      } else if (tag == fourcc("SELF")) {
        for (int n = static_cast<int>(r.u16()); n > 0 && r.ok(); --n) {
          const uint32_t k = r.u32();
          const uint8_t on = static_cast<uint8_t>(r.u8());
          for (uint32_t i = GameState::hash(k), m = 0; m < GameState::kSelfSwitchSlots;
               i = (i + 1) & (GameState::kSelfSwitchSlots - 1), ++m)
            if (gs.self_keys_[i] == 0 || gs.self_keys_[i] == k) {
              gs.self_keys_[i] = k;
              gs.self_on_[i] = on;
              break;
            }
        }
      } else if (tag == fourcc("TIME")) {
        int i = 0;
        for (int n = static_cast<int>(r.u16()); n > 0 && r.ok(); --n, ++i) {
          const uint32_t k = r.u32();
          const int64_t t = r.i64();
          if (i < GameState::kEventTimes) {
            gs.time_keys_[i] = k;
            gs.time_vals_[i] = t;
          }
        }
      } else if (tag == fourcc("BAG ")) {
        for (int n = static_cast<int>(r.u16()); n > 0 && r.ok(); --n) {
          const uint32_t item = r.u32();
          gs.add_item(item, static_cast<int>(r.u16()));
        }
      } else if (tag == fourcc("CARD")) {
        const uint32_t card = r.u32();
        for (int n = static_cast<int>(r.u16()); n > 0 && r.ok(); --n) gs.add_card(r.u32());
        if (r.ok() && gs.has_card(card)) gs.card = card;
      } else if (tag == fourcc("GALR")) {
        for (auto& a : gs.gallery.art) {
          a[0] = static_cast<uint16_t>(r.u16());
          a[1] = static_cast<uint16_t>(r.u16());
        }
        for (uint8_t& f : gs.gallery.flags) f = static_cast<uint8_t>(r.u8());
      } else if (tag == fourcc("BTFR")) {
        GameState::Frontier& f = gs.frontier;
        const int kinds = static_cast<int>(r.u8());
        for (int i = 0; i < kinds && r.ok(); ++i) {
          GameState::Frontier::Record rec;
          rec.current = static_cast<uint16_t>(r.u16());
          rec.previous = static_cast<uint16_t>(r.u16());
          rec.best = static_cast<uint16_t>(r.u16());
          if (i < GameState::Frontier::kKinds) f.records[i] = rec;
        }
        const uint32_t flags = r.u8();
        if (flags & 1) {
          f.in_progress = true;
          f.resting = flags & 2;
          f.kind = static_cast<int8_t>((r.u8() - 1) & 7);
          f.decision = static_cast<uint8_t>(r.u8());
          f.battle = static_cast<uint8_t>(r.u8());
          f.wins = static_cast<uint16_t>(r.u16());
          f.swaps = static_cast<uint16_t>(r.u16());
          for (uint16_t& t : f.trainers) t = static_cast<uint16_t>(r.u16());
          for (int16_t* v : {&f.map, &f.x, &f.y}) *v = static_cast<int16_t>(r.u16());
          for (mon::Party* p : {&f.own, &f.foe, &f.last_foe})
            for (int n = static_cast<int>(r.u8()); n > 0 && r.ok(); --n) {
              mon::Pokemon m;
              read_pokemon(r, &m);
              p->add(m);
            }
        }
      } else if (tag == fourcc("PRTY")) {
        const int n = static_cast<int>(r.u8());
        if (n > mon::kPartySize) return false;
        gs.party.count = 0;
        for (int i = 0; i < n; ++i) {
          mon::Pokemon p;
          read_pokemon(r, &p);
          gs.party.add(p);
        }
      } else if (tag == fourcc("PCBX")) {
        for (int n = static_cast<int>(r.u16()); n > 0 && r.ok(); --n) {
          const int slot = static_cast<int>(r.u16());
          mon::Pokemon p;
          read_pokemon(r, &p);
          if (slot >= 0 && slot < GameState::kBoxSize * GameState::kBoxes) gs.pc[slot] = p;
        }
      } else if (tag == fourcc("BOXN")) {
        const uint32_t current = r.u8();
        gs.current_box = static_cast<uint8_t>(current < GameState::kBoxes ? current : 0);
        for (int n = static_cast<int>(r.u8()); n > 0 && r.ok(); --n) {
          const int box = static_cast<int>(r.u8());
          char name[GameState::kBoxNameBytes] = {};
          r.str(name, sizeof name);
          if (box < GameState::kBoxes) std::memcpy(gs.box_names[box], name, sizeof name);
        }
      } else if (tag == fourcc("WALL")) {
        for (int i = 0, n = static_cast<int>(r.u8()); i < n; ++i) {
          const uint32_t paper = r.u8();
          if (i < GameState::kBoxes && paper <= GameState::kWallpapers) gs.box_papers[i] = static_cast<uint8_t>(paper);
        }
        for (int i = 0, n = static_cast<int>(r.u8()); i < n; ++i) {
          const uint32_t bits = r.u8();
          if (i < static_cast<int>(sizeof gs.papers_won)) gs.papers_won[i] = static_cast<uint8_t>(bits);
        }
      } else if (tag == fourcc("PCIT")) {
        gs.stored_count = 0;
        for (int n = static_cast<int>(r.u16()); n > 0 && r.ok(); --n) {
          const uint32_t item = r.u32();
          gs.store_item(item, static_cast<int>(r.u16()));
        }
      } else if (tag == fourcc("MEMO")) {
        for (int n = static_cast<int>(r.u16()); n > 0 && r.ok(); --n) {
          const int place = static_cast<int>(r.u16());
          mon::Pokemon nobody, *at = &nobody;
          gs.each_place([&](int i, mon::Pokemon& p) {
            if (i == place) at = &p;
          });
          mon::Pokemon& p = *at;
          p.memo.received = r.u32();
          const uint32_t flags = r.u8();
          p.memo.method = static_cast<uint8_t>(flags & 7);
          p.memo.day_care = flags & 8;
          if (flags & 16) {
            p.memo.hatched_map = static_cast<uint16_t>(r.u16());
            p.memo.hatched = r.u32();
          }
          if (flags & 32) {
            p.hat.id = r.u32();
            p.hat.x = static_cast<int8_t>(r.u8());
            p.hat.y = static_cast<int8_t>(r.u8());
            const uint32_t flips = r.u8();
            p.hat.flip_x = flips & 1;
            p.hat.flip_y = flips & 2;
          }
        }
      } else if (tag == fourcc("DEX ")) {
        for (int set = 0; set < 2; ++set)
          for (uint32_t n = r.u32(); n > 0 && r.ok(); --n) {
            const uint32_t id = r.u32();
            if (set == 0) gs.set_dex_seen(id);
            else gs.set_dex_owned(id);
          }
      }
      // Unknown sections (a newer writer) are skipped.
      if (!r.ok()) return false;
    }
    if (old_look) {
      // Until hats were drawn for themselves, the default clothes came with one.
      gs.add_outfit(gs.gender_clothes() ^ GameState::kHatBit);
      if (!gs.hat && gs.worn_clothes() == gs.gender_clothes()) gs.hat = gs.gender_clothes();
    }
    gs.touch();
    return all.left() == 0;
  }
};

const char* save_error_text(SaveError e) {
  switch (e) {
    case SaveError::None: return "ok";
    case SaveError::Short: return "the file is too short";
    case SaveError::Magic: return "not a save file";
    case SaveError::Version: return "made by a newer version";
    case SaveError::Checksum: return "the checksum does not match (damaged)";
    case SaveError::Corrupt: return "its contents are damaged";
  }
  return "?";
}

size_t encode_save(const GameState& gs, const SaveSpot& spot, uint8_t* out, size_t cap) {
  if (cap < kHeader) return 0;
  ByteWriter w(out + kHeader, cap - kHeader);
  SaveCodec::write(w, gs, spot);
  if (!w.ok()) return 0;
  ByteWriter h(out, kHeader);
  h.u32(kMagic);
  h.u16(kSaveVersion);
  h.u16(0);
  h.u32(static_cast<uint32_t>(w.size()));
  h.u32(crc32(out + kHeader, w.size()));
  return kHeader + w.size();
}

SaveError decode_save(const uint8_t* data, size_t size, GameState* gs, SaveSpot* spot) {
  if (!data || size < kHeader) return SaveError::Short;
  ByteReader h(data, kHeader);
  if (h.u32() != kMagic) return SaveError::Magic;
  const uint32_t version = h.u16();
  h.u16();
  const uint32_t len = h.u32(), crc = h.u32();
  if (version == 0 || version > kSaveVersion) return SaveError::Version;
  if (len > size - kHeader) return SaveError::Short;
  if (crc32(data + kHeader, len) != crc) return SaveError::Checksum;
  // Decode into a fresh state first, so a bad file leaves *gs untouched.
  static GameState fresh;
  fresh.~GameState();
  new (&fresh) GameState();
  SaveSpot s;
  ByteReader r(data + kHeader, len);
  if (!SaveCodec::read(r, fresh, s)) return SaveError::Corrupt;
  *gs = fresh;
  *spot = s;
  return SaveError::None;
}

SaveError load_save_file(const char* path, uint8_t* buf, size_t cap, GameState* gs, SaveSpot* spot,
                         int* which) {
  static const char* const kSuffix[3] = {"", ".tmp", ".bak"};
  SaveError first = SaveError::Short;
  for (int i = 0; i < 3; ++i) {
    char name[256];
    if (std::snprintf(name, sizeof name, "%s%s", path, kSuffix[i]) >= static_cast<int>(sizeof name)) break;
    const long n = platform::read_file_into(name, buf, cap);
    if (n <= 0) continue;
    const SaveError e = decode_save(buf, static_cast<size_t>(n), gs, spot);
    if (e == SaveError::None) {
      if (which) *which = i;
      return e;
    }
    if (i == 0) first = e;
  }
  return first;
}

bool write_save_file(const char* path, const GameState& gs, const SaveSpot& spot, uint8_t* buf, size_t cap) {
  const size_t n = encode_save(gs, spot, buf, cap);
  return n > 0 && platform::write_file_atomic(path, buf, n);
}

bool save_slot_path(const char* dir, int slot, char* out, size_t cap) {
  if (slot < 0 || slot >= kSaveSlots || !out || cap == 0) return false;
  const int n = slot == 0 ? std::snprintf(out, cap, "%s/game.sav", dir)
                          : std::snprintf(out, cap, "%s/game%d.sav", dir, slot + 1);
  return n > 0 && static_cast<size_t>(n) < cap;
}

bool delete_save_file(const char* path) {
  static const char* const kSuffix[3] = {"", ".tmp", ".bak"};
  bool ok = true;
  for (const char* suffix : kSuffix) {
    char name[256];
    if (std::snprintf(name, sizeof name, "%s%s", path, suffix) >= static_cast<int>(sizeof name)) return false;
    std::remove(name);
    if (std::FILE* f = std::fopen(name, "rb")) {
      std::fclose(f);
      ok = false;
    }
  }
  return ok;
}

}  // namespace pif::world
