#include "mon/trainers.h"

#include <cmath>
#include <cstring>

#include "core/bytes.h"
#include "mon/fusion.h"

namespace pif::mon {
namespace {
constexpr uint32_t kTrainerSize = 32;
constexpr uint32_t kMonSize = 20, kModeMonSize = 40;

const char* str_at(const PackRecord& r, uint32_t off) {
  if (off >= r.size) return "";
  const char* s = reinterpret_cast<const char*>(r.data + off);
  return std::memchr(s, 0, r.size - off) ? s : "";
}
}  // namespace

bool TrainerData::load(const PackRecord& trnr) {
  rec_ = PackRecord{};
  count_ = 0;
  if (!trnr) return true;  // packs without trainers
  if (trnr.size < 4) return false;
  const int n = rd16(trnr.data);
  const uint32_t mon_size = rd16(trnr.data + 2) ? rd16(trnr.data + 2) : kMonSize;
  if (mon_size != kMonSize && mon_size != kModeMonSize) return false;
  if (4 + kTrainerSize * n > trnr.size) return false;
  for (int i = 0; i < n; ++i) {
    const uint8_t* e = trnr.data + 4 + kTrainerSize * i;
    if (rd32(e + 20) + mon_size * e[18] + 4u * e[19] > trnr.size) return false;
  }
  rec_ = trnr;
  count_ = n;
  mon_size_ = mon_size;
  return true;
}

uint32_t TrainerInfo::item(int i) const {
  return party && i >= 0 && i < item_count ? rd32(party + mon_size * party_count + 4 * i) : 0;
}

bool TrainerData::at(int i, TrainerInfo* out) const {
  if (i < 0 || i >= count_) return false;
  const uint8_t* e = rec_.data + 4 + kTrainerSize * i;
  out->type_hash = rd32(e);
  out->name = str_at(rec_, rd32(e + 4));
  out->type_name = str_at(rec_, rd32(e + 8));
  out->version = rd16(e + 12);
  out->skill = e[14];
  out->type_gender = e[15];
  out->type_id = rd16(e + 16);
  out->party_count = e[18];
  out->item_count = e[19];
  out->party = rec_.data + rd32(e + 20);
  out->mon_size = mon_size_;
  out->lose_text = str_at(rec_, rd32(e + 24));
  out->base_money = rd16(e + 28);
  return true;
}

bool TrainerData::find(uint32_t type_hash, const char* name, int version, TrainerInfo* out) const {
  for (int i = 0; i < count_; ++i) {
    TrainerInfo t;
    at(i, &t);
    if (t.type_hash == type_hash && t.version == version && (!*name || std::strcmp(t.name, name) == 0)) {
      *out = t;
      return true;
    }
  }
  return false;
}

int build_trainer_party(const MonData& data, const TrainerInfo& t, PlaceholderFn placeholder, void* ctx,
                        uint32_t owner_id, Rng& rng, Pokemon out[kPartySize], int force_level, bool hard,
                        SwapFn swap) {
  int n = 0;
  for (int i = 0; i < t.party_count && n < kPartySize; ++i) {
    const uint8_t* e = t.party + t.mon_size * i;
    uint32_t species = rd32(e);
    const uint32_t original = species;
    if (species & kPlaceholderFlag)
      species = placeholder ? placeholder(ctx, static_cast<int>(species & ~kPlaceholderFlag)) : 0;
    else if (swap)
      species = swap(ctx, species, i);
    const bool replaced = species != original;
    const int listed = force_level > 0 ? force_level : e[4];
    int level = listed;
    if (hard && force_level <= 0) {
      level = static_cast<int>(std::ceil(listed * kHardLevels));
      if (level > data.max_level()) level = data.max_level();
    }
    Species s;
    if (!species || !compose_id(data, species, &s)) continue;
    Pokemon p;
    if (!create_pokemon(data, species, level, owner_id, rng, &p)) continue;
    // Moves: the listed ones (learn_move in order) unless the species was
    // swapped in for a placeholder; else Pokemon#reset_moves, as created.
    if (!replaced && rd16(e + 8) != kNone16) {
      int k = 0;
      for (int m = 0; m < kMaxMoves; ++m) {
        const uint16_t mv = rd16(e + 8 + 2 * m);
        if (mv == kNone16) continue;
        MoveInfo mi;
        if (!data.move(mv, &mi)) continue;
        p.moves[k] = mv;
        p.pp[k] = mi.pp;
        p.pp_ups[k] = 0;
        ++k;
      }
      for (; k < kMaxMoves; ++k) {
        p.moves[k] = kNone16;
        p.pp[k] = 0;
        p.pp_ups[k] = 0;
      }
    }
    if (e[5] != 0xFF) {
      p.ability_index = e[5];
      p.ability = ability_for_index(s, p.ability_index, p.personal_id);
    }
    const uint8_t* more = t.mon_size >= kModeMonSize ? e + kMonSize : nullptr;  // TRNM, TRNX
    if (more && rd32(more))
      if (const uint16_t named = data.ability_by_hash(rd32(more)); named != kNone16) p.ability = named;
    // Pokemon#gender= ignores single-gendered species.
    if (s.gender_kind == GenderKind::Ratio) {
      const int g = e[6] != 0xFF ? e[6] : (t.type_gender == 0 ? 0 : 1);
      if (g == 0 || g == 1) p.gender = static_cast<uint8_t>(g);
    }
    p.item = data.item_number(rd32(e + 16));
    const int natures = data.nature_total() > 0 ? data.nature_total() : 1;
    p.nature = static_cast<uint8_t>(e[7] != 0xFF ? e[7] : (species + static_cast<uint32_t>(t.type_id)) % natures);
    const int iv = listed / 2 < kIvMax ? listed / 2 : kIvMax;
    const int ev = listed * 3 / 2 < 510 / 6 ? listed * 3 / 2 : 510 / 6;
    for (int k = 0; k < kStatCount; ++k) {
      p.iv[k] = more && (more[16] & 1) ? more[4 + k] : static_cast<uint8_t>(iv);
      p.ev[k] = more && (more[16] & 2) ? more[10 + k] : static_cast<uint8_t>(ev);
    }
    if (more && (more[16] & 4)) p.happiness = more[17];
    calc_stats(data, s, &p);
    p.hp = p.stats[kHp];
    out[n++] = p;
  }
  return n;
}

}  // namespace pif::mon
