#pragma once
#include <cstdint>

#include "mon/fusion.h"
#include "mon/hat.h"
#include "mon/mon_data.h"

// One Pokémon, as stored in the party and in saves. Plain data with fixed
// sizes (no pointers) so it can be written to a save as-is.
namespace pif::mon {

constexpr int kMaxMoves = 4;
constexpr int kIvMax = 31;
constexpr int kNicknameBytes = 24;
constexpr int kPartySize = 6;
constexpr int kMaxLearned = 32;

// Pokemon#shiny?, #body_shiny and #head_shiny. A fusion met already fused has
// neither half's.
constexpr uint8_t kShiny = 1, kShinyBody = 2, kShinyHead = 4;

enum class Status : uint8_t { None, Sleep, Poison, Burn, Paralysis, Frozen };

// How the player got a Pokémon, for its Trainer Memo.
struct Memo {
  enum Method : uint8_t { Met, Egg, Traded, None, Fateful };  // Pokemon#obtain_method
  uint32_t received = 0;     // seconds since 1970, 0 = not known (older saves)
  uint32_t hatched = 0;
  uint16_t hatched_map = 0;
  uint8_t method = Met;
  bool day_care = false;     // obtain_text "Day-Care Couple"
};

struct Pokemon {
  uint16_t body = 0;  // base species id; with head == 0 this is the species
  uint16_t head = 0;  // 0 = not fused
  uint8_t level = 1;
  uint8_t nature = 0;
  uint8_t gender = 2;  // 0 male, 1 female, 2 genderless
  uint8_t happiness = 0;
  uint8_t hidden_power = 0;  // Hidden Power's type + 1, 0 = from the IVs (hiddenPowerType)
  uint32_t exp = 0;
  uint32_t personal_id = 0;
  uint32_t owner_id = 0;
  uint8_t iv[kStatCount] = {};
  uint8_t ev[kStatCount] = {};
  uint16_t ability = kNone16;  // ABIL index
  uint8_t ability_index = 0;   // 0/1 normal, 2+ hidden (Pokemon#ability_index)
  uint8_t shiny = 0;           // 0 = not; else kShiny, and for a fusion which halves were
  uint16_t moves[kMaxMoves] = {kNone16, kNone16, kNone16, kNone16};  // MOVE indices
  uint8_t pp[kMaxMoves] = {};
  uint8_t pp_ups[kMaxMoves] = {};
  uint16_t hp = 0;
  uint16_t stats[kStatCount] = {};  // stats[kHp] = total HP
  Status status = Status::None;
  uint8_t status_count = 0;
  uint16_t item = 0;          // ITMN id_number, 0 = none
  uint16_t obtain_map = 0;
  uint8_t obtain_level = 0;
  uint8_t sprite = 0;         // which of its drawings the player picked (SpritePack), 0 = the main one
  uint8_t ball = 0;           // $BallTypes index (battle/capture.cpp)
  uint16_t egg_steps = 0;     // steps left until it hatches, 0 = not an egg (steps_to_hatch)
  uint32_t body_exp = 0;      // the halves' EXP, for unfusing (pbUnfuse)
  uint32_t head_exp = 0;
  char nickname[kNicknameBytes] = {};  // empty = species name
  // Pokemon#learned_moves, oldest first: the moves it has forgotten. It may
  // know some of them again; remembered_moves sorts that out.
  uint16_t learned[kMaxLearned] = {};
  uint8_t learned_n = 0;
  Hat hat;
  Memo memo;

  bool exists() const { return body != 0; }
  bool egg() const { return egg_steps != 0; }
  bool able() const { return exists() && !egg() && hp > 0; }
  bool fused() const { return head != 0; }
  // The halves the other way round (DNA Reversers).
  uint8_t shiny_swapped() const {
    return static_cast<uint8_t>((shiny & kShiny) | (shiny & kShinyBody ? kShinyHead : 0) | (shiny & kShinyHead ? kShinyBody : 0));
  }
  uint32_t species_id(int nb_pokemon) const {
    return head ? static_cast<uint32_t>(body) * nb_pokemon + head : base_id(body);
  }
};

// Small deterministic PRNG (xorshift32) so creation is testable.
// Pokemon::ball of the balls that matter after the catch (39 and 27 in the
// game's own list).
constexpr uint8_t kRocketBall = 24, kVirusBall = 28;

struct Rng {
  uint32_t state = 0x2545F491u;
  uint32_t next() {
    uint32_t x = state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return state = x ? x : 0x2545F491u;
  }
  int below(int n) { return n > 0 ? static_cast<int>(next() % static_cast<uint32_t>(n)) : 0; }
};

// pbHiddenPower: a type index (-1 = none) and the power (30-70, gen 5 rules).
int hidden_power_type(const MonData& data, const Pokemon& p);
int hidden_power_strength(const Pokemon& p);

// Pokemon#calcHP / #calcStat. nature_pct is 90, 100 or 110.
int calc_hp(int base, int level, int iv, int ev);
int calc_stat(int base, int level, int iv, int ev, int nature_pct);

// Pokemon.new(species, level): random IVs and personal id, nature, gender,
// ability from the personal id, the last four level-up moves, full HP.
bool create_pokemon(const MonData& data, uint32_t species_id, int level, uint32_t owner_id, Rng& rng,
                    Pokemon* out);

// pbGenerateWildPokemon: the item a wild Pokémon may hold (50 / 5 / 1 % of its
// species' three items, 60 / 20 / 5 % when the first party Pokémon has Compound
// Eyes). A fusion has each of the three from either half (get_wild_item).
void give_wild_item(const MonData& data, bool compound_eyes, Rng& rng, Pokemon* p);

// Recomputes stats and keeps the HP lost (Pokemon#calc_stats).
void calc_stats(const MonData& data, const Species& s, Pokemon* p);
// Pokemon#reset_moves.
void reset_moves(const MonData& data, const Species& s, Pokemon* p);
// The species ability chosen by ability_index (Pokemon#ability_id).
uint16_t ability_for_index(const Species& s, int ability_index, uint32_t personal_id);
// The Ability Ball: the species' last hidden ability.
void random_ability(const MonData& data, Pokemon* p, Rng& rng);  // getAbilityList.sample: any, hidden ones too
void set_last_hidden_ability(const MonData& data, Pokemon* p);
// Teaching (TMs, HMs, move tutors): whether p can learn the move at all
// (a fusion if either half can), and learning it into a slot. Slots past the
// known moves append; the move forgotten makes way with full PP.
enum class TeachCheck : uint8_t { Ok, Knows, Incompatible };
TeachCheck can_teach(const MonData& data, const Pokemon& p, uint16_t move);
int move_count(const Pokemon& p);
bool teach_move(const MonData& data, Pokemon* p, uint16_t move, int slot);
// Pokemon#add_learned_move, called with a move that makes way for another.
// A full list drops its oldest.
void add_learned_move(Pokemon* p, uint16_t move);
// The moves it can take up again (pbRememberMoves): those it once knew, still
// may learn and doesn't know now. Returns how many, at most cap.
int remembered_moves(const MonData& data, const Pokemon& p, uint16_t* out, int cap);
// Pokémon from saves that didn't keep learned moves: the ones it came with.
void seed_learned_moves(const MonData& data, Pokemon* p);
// Pokemon#name=: an empty name or the species' own clears the nickname.
constexpr int kMaxNameSize = 16;  // Pokemon::MAX_NAME_SIZE
void set_nickname(Pokemon* p, const Species& s, const char* name);
// Pokemon#changeHappiness. map_id: where the player is (+1 where it was caught).
enum class Happy : uint8_t { None, EvBerry, Vitamin, Wing, Powder, EnergyRoot, RevivalHerb, BattleItem };
void change_happiness(const MonData* data, Pokemon* p, Happy how, int map_id);
// Pokemon::Move#total_pp: with the PP Ups used on it.
int total_pp(const MonData& data, const Pokemon& p, int slot);
// Display name: nickname or species name.
const char* display_name(const Pokemon& p, const Species& s);

// Fuses body + head as the splicers do (048_Fusion/PokemonFusion.rb): the
// head mon is consumed; level (2*max + min) / 3, or max with Super
// Splicers; IVs averaged, or the higher of each with Super Splicers; EXP of
// both halves kept for unfusing; the body's HP loss is kept (calc_stats).
// The player's choices on the fusion screen are arguments:
//  - moves: the four moves to keep (kNone16 for empty slots);
//  - ability: one of fusion_ability_choices();
//  - nature: the body's or the head's.
struct FuseChoices {
  uint16_t moves[kMaxMoves] = {kNone16, kNone16, kNone16, kNone16};
  uint8_t pp[kMaxMoves] = {};
  uint16_t ability = kNone16;
  uint8_t nature = 0;
};
// The two abilities the fusion screen offers. pbChooseAbility receives the
// parts' ability objects as its "hidden" flags, which are always truthy, so
// the offer is abilityList[4] and [5]: the body's and the head's hidden slot.
void fusion_ability_choices(const Species& fused, uint16_t out[2]);
// Pokemon::shiny of the two fused.
uint8_t fused_shiny(const Pokemon& body, const Pokemon& head);
bool fuse(const MonData& data, const Pokemon& body, const Pokemon& head, bool super_splicers,
          const FuseChoices& choices, Pokemon* out);
// pbUnfuse (052_AddOns/New Items effects.rb): *fused becomes its body half
// and *head_out a new Pokémon of the head species. Each half gets the EXP it
// had when fused plus everything the fusion gained since (body_exp and
// head_exp carry both, see battle/exp.cpp); the body keeps IVs, nature, HP
// lost and status, takes Pokemon.new's moves at the fused level and loses
// its nickname. A fusion with no recorded EXP uses the old method (75% of
// the level for both). Returns false for a Pokémon that isn't fused.
bool unfuse(const MonData& data, Pokemon* fused, Pokemon* head_out, Rng& rng);

// Party of up to six (Trainer#party).
struct Party {
  Pokemon mons[kPartySize];
  int count = 0;
  bool add(const Pokemon& p) {
    if (count >= kPartySize) return false;
    mons[count++] = p;
    return true;
  }
  void remove(int i);
  int able_count() const;
  int count_hatched() const;  // without the eggs (Trainer#pokemon_count)
  int first() const;          // Trainer#first_pokemon: the first that is no egg, or -1
};

}  // namespace pif::mon
