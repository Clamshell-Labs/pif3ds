// Script calls of Violet City, the Ruins of Alph, Azalea Town and around:
// letter puzzles, "A,B,C" lists, Hidden Power and what Eusine and the monk ask.
#include <cstdio>
#include <cstring>

#include "core/symbol.h"
#include "mon/fusion.h"
#include "world/world.h"

namespace pif::world {

const char* const kPlates[kPlateCount][2] = {
    {"FISTPLATE", "FIGHTING"}, {"SKYPLATE", "FLYING"},     {"TOXICPLATE", "POISON"}, {"EARTHPLATE", "GROUND"},
    {"STONEPLATE", "ROCK"},    {"INSECTPLATE", "BUG"},     {"SPOOKYPLATE", "GHOST"}, {"IRONPLATE", "STEEL"},
    {"FLAMEPLATE", "FIRE"},    {"SPLASHPLATE", "WATER"},   {"MEADOWPLATE", "GRASS"}, {"ZAPPLATE", "ELECTRIC"},
    {"MINDPLATE", "PSYCHIC"},  {"ICICLEPLATE", "ICE"},     {"DRACOPLATE", "DRAGON"}, {"DREADPLATE", "DARK"},
    {"PIXIEPLATE", "FAIRY"}};

namespace {
constexpr int kVarFusions = 126, kVarEliteFour = 174;
constexpr uint32_t kSomeoneElse = 99;  // the owner number the monk's script gives

// The k-th entry of "A,B,C": its start and length, or nullptr.
const char* entry(const char* list, int k, int* len) {
  if (k < 0 || !*list) return nullptr;
  for (; k > 0; --k) {
    list = std::strchr(list, ',');
    if (!list) return nullptr;
    ++list;
  }
  *len = static_cast<int>(std::strcspn(list, ","));
  return list;
}
}  // namespace

bool World::johto_call(Native id, int map_id, int event_id, const Value* a, int argc, Value* ret) {
  static char out[GameState::kTextLen];
  GameState& gs = *gs_;
  auto text = [&](int i) { return i < argc && a[i].kind == Value::Str ? a[i].s : ""; };
  auto num = [&](int i, int32_t def) { return i < argc && a[i].kind != Value::Str ? a[i].i : def; };
  auto mon_at = [&](int slot) { return mons_ && slot >= 0 && slot < gs.party.count ? &gs.party.mons[slot] : nullptr; };
  auto type_name = [&](int t) { return t >= 0 && t < mons_->type_total() ? mons_->type_name(static_cast<uint8_t>(t)) : ""; };
  auto type_of = [&](uint32_t hash) {
    for (int t = 0; mons_ && hash && t < mons_->type_total(); ++t)
      if (mons_->type_hash(static_cast<uint8_t>(t)) == hash) return t;
    return -1;
  };
  int len = 0;

  switch (id) {
    case Native::StrStartsP:  // strStarts?(text, start)
      *ret = Value::of_bool(std::strncmp(text(0), text(1), std::strlen(text(1))) == 0);
      return true;
    case Native::StrFirst:
      std::snprintf(out, sizeof out, "%.*s", num(1, 0) > 0 ? static_cast<int>(num(1, 0)) : 0, text(0));
      *ret = Value::of_str(out);
      return true;
    case Native::StrSameAtP: {  // a[i] == b[i]; past the end both are nil
      const size_t i = num(2, 0) > 0 ? static_cast<size_t>(num(2, 0)) : 0;
      const char x = i < std::strlen(text(0)) ? text(0)[i] : 0, y = i < std::strlen(text(1)) ? text(1)[i] : 0;
      *ret = Value::of_bool(x == y);
      return true;
    }
    case Native::ShuffleParts: {  // "ABC,DE": the letters of each part mixed, then joined
      size_t n = 0;
      for (int k = 0; const char* part = entry(text(0), k, &len); ++k) {
        if (n + static_cast<size_t>(len) >= sizeof out) break;
        std::memcpy(out + n, part, static_cast<size_t>(len));
        for (int i = len - 1; i > 0; --i) {
          const int j = random(i + 1);
          const char c = out[n + static_cast<size_t>(i)];
          out[n + static_cast<size_t>(i)] = out[n + static_cast<size_t>(j)];
          out[n + static_cast<size_t>(j)] = c;
        }
        n += static_cast<size_t>(len);
      }
      out[n] = 0;
      *ret = Value::of_str(out);
      return true;
    }

    // Lists of item symbols, "A,B,C".
    case Native::ListCount: {
      int n = 0;
      while (entry(text(0), n, &len)) ++n;
      *ret = Value::of_int(n);
      return true;
    }
    case Native::ListTake: {  // the item at an index, 0 = none there
      const char* p = entry(text(0), num(1, -1), &len);
      char name[40];
      std::snprintf(name, sizeof name, "%.*s", p ? len : 0, p ? p : "");
      *ret = Value::of_int(p ? static_cast<int32_t>(symbol_hash(name)) : 0);
      return true;
    }
    case Native::ListDrop: case Native::ItemNames: {
      // The list without one entry; or the items' names, each with a comma.
      const bool names = id == Native::ItemNames;
      size_t n = 0;
      out[0] = 0;
      for (int k = 0; const char* p = entry(text(0), k, &len); ++k) {
        if (!names && k == num(1, -1)) continue;
        char sym[40], piece[64];
        std::snprintf(sym, sizeof sym, "%.*s", len, p);
        const char* name = names && scripts_ ? scripts_->item_name(symbol_hash(sym)) : nullptr;
        std::snprintf(piece, sizeof piece, "%s%s%s", !names && n ? "," : "", name ? name : sym, names ? "," : "");
        if (n + std::strlen(piece) >= sizeof out) break;
        n += static_cast<size_t>(std::snprintf(out + n, sizeof out - n, "%s", piece));
      }
      *ret = Value::of_str(out);
      return true;
    }

    // Hidden Power and the plates.
    case Native::PlateType:
      *ret = Value::of_int(0);
      for (const auto& p : kPlates)
        if (symbol_hash(p[0]) == static_cast<uint32_t>(num(0, 0))) *ret = Value::of_int(static_cast<int32_t>(symbol_hash(p[1])));
      return true;
    case Native::TypeName:
      *ret = Value::of_str(mons_ ? type_name(type_of(static_cast<uint32_t>(num(0, 0)))) : "");
      return true;
    case Native::HiddenPowerName: {
      const mon::Pokemon* p = mon_at(num(0, -1));
      *ret = Value::of_str(p ? type_name(mon::hidden_power_type(*mons_, *p)) : "");
      return true;
    }
    case Native::SetHiddenPower: {  // of the Pokémon that has just learned the move
      const int t = type_of(static_cast<uint32_t>(num(0, 0)));
      if (tutor_slot_ < 0 || tutor_slot_ >= gs.party.count || t < 0 || t >= 63) return true;
      gs.party.mons[tutor_slot_].hidden_power = static_cast<uint8_t>(t + 1);
      gs.touch();
      return true;
    }

    // The party.
    case Native::PartyIsP: case Native::PartyHasPartP: {
      const mon::Pokemon* p = mon_at(num(0, -1));
      const uint32_t want = argc > 1 ? species_from_value(a[1]) : 0;
      if (!p || !want) return true;
      *ret = Value::of_bool(id == Native::PartyIsP ? p->species_id(mons_->nb_pokemon()) == want
                                                   : p->body == want || p->head == want);
      return true;
    }
    case Native::IsForeignP: {
      const mon::Pokemon* p = mon_at(num(0, -1));
      *ret = Value::of_bool(p && p->owner_id != gs.trainer_id);
      return true;
    }
    case Native::DisownPokemon:
      if (!mon_at(num(0, -1))) return true;
      gs.party.mons[num(0, 0)].owner_id = kSomeoneElse;
      gs.touch();
      return true;

    case Native::GameStats:  // the first lines of Kernel.sumGameStats; a variable holds no more
      std::snprintf(out, sizeof out, "Seen %d Pok\xC3\xA9mon\nCaught %d Pok\xC3\xA9mon\nBeat the Elite Four %d times\nFused %d Pok\xC3\xA9mon",
                    gs.dex_seen_count(), gs.dex_owned_count(), static_cast<int>(gs.variable(kVarEliteFour)),
                    static_cast<int>(gs.variable(kVarFusions)));
      *ret = Value::of_str(out);
      return true;
    case Native::TerrainUnder: *ret = Value::of_int(terrain_tag_at(player().x, player().y)); return true;
    case Native::SetSeen: {
      const uint32_t species = argc > 0 ? species_from_value(a[0]) : 0;
      if (species) gs.set_dex_seen(species);
      gs.touch();
      return true;
    }

    case Native::NameSwitch: {  // listSwitch("1,3-5", on, letter): these events' self switch, but not under the player
      const int ch = argc > 2 && a[2].kind == Value::Str ? (a[2].s[0] - 'A') & 3 : 0;
      int slot = 0, k = 0;
      for (int n = 0; const char* p = entry(text(0), n, &len); ++n) {
        int first = 0, last = 0;
        if (std::sscanf(p, "%d-%d", &first, &last) < 2) last = first;
        for (int ev = first; ev > 0 && ev <= last && ev < first + 256; ++ev) {
          if (!find_event(map_id, ev, &slot, &k)) continue;
          const EventState& e = slots_[slot].ev[k];
          if (e.x != player_.x || e.y != player_.y) gs.set_self_switch(map_id, ev, ch, argc > 1 && a[1].truthy());
        }
      }
      return true;
    }
    case Native::EventBlockedP: {
      int slot, k;
      *ret = Value::of_bool(!find_event(map_id, event_id, &slot, &k) || !event_can_move(slots_[slot], k, slots_[slot].ev[k].dir));
      return true;
    }
    case Native::StopRoute: {
      int slot, k;
      if (find_event(map_id, num(0, 0), &slot, &k)) slots_[slot].ev[k].route = {};
      return true;
    }
    case Native::PartyLevel: {
      const mon::Pokemon* p = mon_at(num(0, -1));
      *ret = Value::of_int(p ? p->level : 0);
      return true;
    }
    case Native::PlayerToEvent: {  // $game_player.x, y = the event's: the player glides there
      int slot, k;
      if (!find_event(map_id, event_id, &slot, &k)) return true;
      player_.x = slots_[slot].ev[k].x;
      player_.y = slots_[slot].ev[k].y;
      return true;
    }
    case Native::PerimeterPos: {  // perimeterPos(vx, vy, edge): just off the 15x11 tiles around the player
      const int edge = argc > 2 ? num(2, 0) : static_cast<int>(gs.mon_rng.below(4));
      const int along = static_cast<int>(gs.mon_rng.below(edge < 2 ? 16 : 12));
      const int x = edge < 2 ? player_.x - 7 + along : player_.x + (edge == 2 ? -7 : 8);
      const int y = edge >= 2 ? player_.y - 5 + along : player_.y + (edge == 0 ? -5 : 6);
      gs.set_variable(num(0, 1), x);
      gs.set_variable(num(1, 2), y);
      return true;
    }
    default: return true;
  }
}

}  // namespace pif::world
