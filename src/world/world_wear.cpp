// Clothes, hats and hairstyles (050_Outfits): what the player owns and wears,
// and the shops, salons and dyes, whose screen the app shows (GameRequest::Wear).
#include <cstdio>
#include <cstring>

#include "world/world.h"

namespace pif::world {

namespace {
constexpr int kVarCity = 291;
// Codes for one hat or piece of clothing in a game variable.
constexpr int kHatCode = 1000, kClothesCode = 2000;

constexpr uint32_t tag_hash(const char* capitals) { return symbol_hash(capitals); }

// Goldenrod's hat stalls (map 240), by the variable that keeps their stock.
struct Stall {
  int variable;
  const char *tag, *tag2;
};
constexpr Stall kStalls[] = {{317, "WEATHER-WARM", ""}, {318, "WEATHER-COLD", ""}, {321, "GLASSES", ""},
                             {322, "MASK", ""},         {323, "HAT", ""},          {324, "HAIRCLIP", "HEADBAND"}};

// get_regional_sets_tags: the switches of the hair collections.
struct Region {
  int sw;
  const char* tag;
};
constexpr Region kRegions[] = {{1059, "KANTO"}, {1060, "JOHTO"}, {1061, "HOENN"}, {1062, "SINNOH"}, {1063, "UNOVA"},
                               {1064, "KALOS"}, {1065, "ALOLA"}, {1066, "GALAR"}, {1067, "PALDEA"}};

// Calls f(part, length) for each part of "a,b,c".
template <typename F>
void each_part(const char* list, F f) {
  while (*list) {
    const size_t n = std::strcspn(list, ",");
    if (n) f(list, n);
    list += n + (list[n] == ',');
  }
}

uint32_t part_hash(const char* s, size_t n, bool capitals) {
  char word[48];
  if (n >= sizeof word) return 0;
  for (size_t i = 0; i < n; ++i) word[i] = capitals && s[i] >= 'a' && s[i] <= 'z' ? static_cast<char>(s[i] - 32) : s[i];
  word[n] = 0;
  return symbol_hash(word);
}
}  // namespace

const char* World::outfit_name(WearKind kind, uint32_t id) const {
  WearData::Item it;
  return scripts_ && scripts_->wear().find(kind, id, &it) ? it.name : "";
}

// Adds the items with this tag to the request's stock, in the game's order.
void World::stock_tag(uint32_t tag) {
  const WearData& wear = scripts_->wear();
  WearData::Item it;
  for (int i = 0; wear.get(game_req_.wear, i, &it); ++i)
    if (it.looks && wear.has_tag(game_req_.wear, i, tag)) stock_item(it.id);
}

void World::stock_item(uint32_t id) {
  if (scripts_->wear().index_of(game_req_.wear, id) < 0) return;
  for (int i = 0; i < game_req_.card_count; ++i)
    if (game_req_.cards[i] == id) return;
  if (game_req_.card_count < GameRequest::kMaxCards) game_req_.cards[game_req_.card_count++] = id;
}

bool World::open_wear(Interpreter& in, Interpreter::Await how) {
  game_accepted_ = false;
  game_pending_ = true;
  game_taken_ = false;
  game_owner_ = &in;
  in.await_message(how);
  return false;
}

bool World::wear_call(Interpreter& in, Native id, const Value* a, int argc, Value* ret) {
  GameState& gs = *gs_;
  auto str = [&](int i) { return i < argc && a[i].kind == Value::Str ? a[i].s : ""; };
  auto num = [&](int i) { return i < argc && a[i].kind != Value::Str ? a[i].i : 0; };
  auto hash = [&](int i) { return *str(i) ? symbol_hash(str(i)) : 0u; };
  char buf[160];
  auto say = [&](int32_t result) {
    show_message(buf, false);
    msg_owner_ = &in;
    in.await_message(Interpreter::Await::Fixed, result);
    return false;
  };
  auto obtained = [&](const char* name, bool hat) {
    std::snprintf(buf, sizeof buf, "\\me[Key item get]You obtained the \\c[1]%s\\c[0]!", *name ? name : hat ? "new hat" : "new clothes");
    return say(1);
  };
  switch (id) {
    case Native::SetupStartingOutfit: gs.start_outfit(); return true;
    case Native::IsWearingClothes: *ret = Value::of_bool(hash(0) == gs.worn_clothes()); return true;
    case Native::IsWearingHairstyle: *ret = Value::of_bool(hash(0) == gs.worn_hair()); return true;
    case Native::IsWearingHat: *ret = Value::of_bool(hash(0) == gs.hat || (hash(0) && hash(0) == gs.hat2)); return true;
    case Native::WearsHat: *ret = Value::of_bool(gs.hat != 0); return true;
    case Native::HasClothes: *ret = Value::of_bool(hash(0) == gs.gender_clothes() || gs.has_outfit(hash(0))); return true;
    case Native::HasHatP: *ret = Value::of_bool(gs.has_outfit(hash(0) ^ GameState::kHatBit)); return true;
    case Native::UnlockHat: gs.add_outfit(hash(0) ^ GameState::kHatBit); return true;
    case Native::ObtainClothes: case Native::ObtainHat: {
      // obtainOutfitMessage. The exporter adds the "Would you like to put it
      // on right now?" question.
      const bool hat = id == Native::ObtainHat;
      gs.add_outfit(hat ? hash(0) ^ GameState::kHatBit : hash(0));
      return obtained(outfit_name(hat ? WearKind::Hat : WearKind::Clothes, hash(0)), hat);
    }
    case Native::PutOnHat:  // (hat, silent, as the second one)
      (argc > 2 && a[2].truthy() ? gs.hat2 : gs.hat) = hash(0);
      gs.touch();
      *ret = Value::of_bool(true);
      return true;
    case Native::PutOnClothes:
      gs.clothes = hash(0);
      gs.touch();
      *ret = Value::of_bool(true);
      return true;
    case Native::RandomizeOutfit: {  // randomizePlayerOutfitUnlocked: a makeover from what the player owns
      auto pick = [&](bool hats) {
        uint32_t got = 0;
        int seen = 0;
        for (int i = 0; i < gs.outfit_count; ++i) {
          const uint32_t it = hats ? gs.outfits[i] ^ GameState::kHatBit : gs.outfits[i];
          if (scripts_ && scripts_->wear().index_of(hats ? WearKind::Hat : WearKind::Clothes, it) >= 0 && random(++seen) == 0) got = it;
        }
        return got;
      };
      gs.hat = pick(true);
      gs.hat2 = random(3) == 0 ? 0 : pick(true);
      if (gs.hat2 == gs.hat) gs.hat2 = 0;
      gs.clothes = pick(false);
      WearData::Item hair;
      if (scripts_ && scripts_->wear().get(WearKind::Hair, random(scripts_->wear().count(WearKind::Hair)), &hair) && hair.looks) {
        gs.hair = hair.id;
        gs.hair_version = static_cast<uint8_t>(1 + random(hair.looks < 4 ? hair.looks : 4));
      }
      gs.hair_dye = static_cast<int16_t>(random(2) ? random(36) * 10 : 0);
      gs.touch();
      return true;
    }
    case Native::Boutique: {
      // The designer in Saffron (getOutfitForPokemon). 0: something not owned
      // yet that suits the Pokémon in party slot b, as a code; 1: obtain what
      // a code stands for; 2: put it on.
      const int step = num(0), v = num(1);
      *ret = Value::of_int(0);
      if (!scripts_) return true;
      const WearData& wear = scripts_->wear();
      if (step == 0) {
        if (!mons_ || v < 0 || v >= gs.party.count) return true;
        const mon::Pokemon& p = gs.party.mons[v];
        uint32_t tags[3] = {};
        for (int half = 0; half < (p.head ? 2 : 1); ++half) {
          mon::BaseSpecies sp;
          if (!mons_->species(half ? p.head : p.body, &sp)) continue;
          char tag[48] = "POKEMON-";  // and its name's letters and digits
          int n = 8;
          for (const char* s = sp.name; *s && n < 47; ++s)
            if ((*s >= '0' && *s <= '9') || (*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z'))
              tag[n++] = *s >= 'a' ? static_cast<char>(*s - 32) : *s;
          tag[n] = 0;
          tags[half] = symbol_hash(tag);
        }
        if (p.head) tags[2] = tag_hash("POKEMON-FUSED");
        int found[2] = {}, got[2] = {};
        for (int k = 0; k < 2; ++k) {
          const WearKind kind = k ? WearKind::Clothes : WearKind::Hat;
          WearData::Item it;
          for (int i = 0; wear.get(kind, i, &it); ++i) {
            if (!it.looks || gs.has_outfit(k ? it.id : it.id ^ GameState::kHatBit)) continue;
            bool fits = false;
            for (uint32_t t : tags) fits |= t && wear.has_tag(kind, i, t);
            if (fits && random(++found[k]) == 0) got[k] = i;
          }
        }
        if (!found[0] && !found[1]) return true;
        const int k = !found[0] || (found[1] && random(2));
        *ret = Value::of_int((k ? kClothesCode : kHatCode) + got[k]);
        return true;
      }
      const bool hat = v < kClothesCode;
      WearData::Item it;
      if (v < kHatCode || !wear.get(hat ? WearKind::Hat : WearKind::Clothes, v - (hat ? kHatCode : kClothesCode), &it)) return true;
      if (step == 2) {
        (hat ? gs.hat : gs.clothes) = it.id;
        gs.touch();
        return true;
      }
      gs.add_outfit(hat ? it.id ^ GameState::kHatBit : it.id);
      return obtained(it.name, hat);
    }
    default: break;
  }

  // The rest open the screen.
  if (game_pending_ || !scripts_) return true;
  game_req_ = GameRequest{};
  game_req_.kind = GameRequest::Kind::Wear;
  using Mode = GameRequest::WearMode;
  if (id == Native::ChangeOutfit) {
    game_req_.wear_mode = Mode::Wardrobe;
    game_req_.wear = WearKind::Clothes;
    return open_wear(in, Interpreter::Await::Choice);
  }
  if (id == Native::SelectClothesColor || id == Native::SelectHatColor || id == Native::SelectHairColor) {
    game_req_.wear_mode = Mode::Dye;
    game_req_.wear = id == Native::SelectClothesColor ? WearKind::Clothes : id == Native::SelectHatColor ? WearKind::Hat : WearKind::Hair;
    return open_wear(in, Interpreter::Await::YesNo);
  }
  game_req_.wear_mode = Mode::Shop;
  if (id == Native::HatStall) {
    // Three hats of the stall's kind, the same ones until the variable changes.
    const int var = num(0);
    game_req_.wear = WearKind::Hat;
    for (const Stall& s : kStalls)
      if (s.variable == var) {
        stock_tag(tag_hash(s.tag));
        if (*s.tag2) stock_tag(tag_hash(s.tag2));
      }
    int n = 0;
    const WearData& wear = scripts_->wear();
    for (int i = 0; i < game_req_.card_count; ++i)
      if (!wear.has_tag(WearKind::Hat, wear.index_of(WearKind::Hat, game_req_.cards[i]), tag_hash("SPECIAL")))
        game_req_.cards[n++] = game_req_.cards[i];
    uint32_t seed = static_cast<uint32_t>(gs.variable(var)) * 2654435761u + 1;
    for (int i = 0; i < 3 && i < n; ++i) {
      seed = seed * 1664525u + 1013904223u;
      const int j = i + static_cast<int>((seed >> 16) % static_cast<uint32_t>(n - i));
      const uint32_t hat = game_req_.cards[i];
      game_req_.cards[i] = game_req_.cards[j];
      game_req_.cards[j] = hat;
    }
    game_req_.card_count = n < 3 ? n : 3;
  } else {
    // wearShop(kind, free, "tags", ids...): the ids, then what has one of the
    // tags ("*" = the city's); with "default" also the unlocked collections.
    game_req_.wear = static_cast<WearKind>(num(0) >= 0 && num(0) <= 2 ? num(0) : 0);
    game_req_.free = num(1) != 0;
    for (int i = 3; i < argc; ++i) each_part(str(i), [&](const char* s, size_t n) { stock_item(part_hash(s, n, false)); });
    bool base = false;
    each_part(str(2), [&](const char* s, size_t n) {
      const uint32_t city = static_cast<uint32_t>(gs.variable(kVarCity)), tag = part_hash(s, n, true);
      stock_tag(*s != '*' ? tag : city ? city : tag_hash("PEWTER"));
      base |= tag == tag_hash("DEFAULT");
    });
    for (const Region& r : kRegions)
      if (base && gs.switch_on(r.sw)) stock_tag(tag_hash(r.tag));
    if (base && game_req_.wear == WearKind::Hair) stock_item(symbol_hash("bald"));
  }
  return open_wear(in, Interpreter::Await::Choice);
}

}  // namespace pif::world
