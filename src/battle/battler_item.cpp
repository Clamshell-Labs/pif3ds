// PokeBattle_Battler: 006_Battler_AbilityAndItem, the held item part:
// losing, using up and checking items. What each item does is in items.cpp.
#include "battle/items.h"

namespace pif::battle {

void Battler::set_item(uint32_t h) {
  item = h;
  if (pokemon) pokemon->item = battle->data->item_number(h);
}

const char* Battler::item_name() const { return battle->item_name(item); }

bool Battler::has_active_item(uint32_t h, bool ignore_fainted) const {
  return item == h && h != 0 && item_active(ignore_fainted);
}

bool Battler::has_active_item_any(std::initializer_list<uint32_t> hs, bool ignore_fainted) const {
  for (uint32_t h : hs)
    if (has_active_item(h, ignore_fainted)) return true;
  return false;
}

// unlosableItem?: mail, and what changes an unfused legendary's form. There
// are no Mega Stones.
bool Battler::unlosable_item(uint32_t h) const {
  if (h == 0) return false;
  if (battle->item_is(h, "Mail")) return true;
  if (effects[Transform]) return false;
  constexpr uint32_t kArceus = 315, kKyogre = 340, kGroudon = 341, kGiratina = 345, kGenesect = 348;
  switch (h) {
    case "FISTPLATE"_h: case "SKYPLATE"_h: case "TOXICPLATE"_h: case "EARTHPLATE"_h: case "STONEPLATE"_h:
    case "INSECTPLATE"_h: case "SPOOKYPLATE"_h: case "IRONPLATE"_h: case "FLAMEPLATE"_h: case "SPLASHPLATE"_h:
    case "MEADOWPLATE"_h: case "ZAPPLATE"_h: case "MINDPLATE"_h: case "ICICLEPLATE"_h: case "DRACOPLATE"_h:
    case "DREADPLATE"_h: case "PIXIEPLATE"_h: return species == kArceus && ability == "MULTITYPE"_h;
    case "BLUEORB"_h: return species == kKyogre;
    case "REDORB"_h: return species == kGroudon;
    case "GRISEOUSORB"_h: return species == kGiratina;
    case "BURNDRIVE"_h: case "CHILLDRIVE"_h: case "DOUSEDRIVE"_h: case "SHOCKDRIVE"_h: return species == kGenesect;
    default: return false;
  }
}

uint32_t& Battler::initial_item() { return battle->initial_items[own_side()][pokemon_index]; }
uint32_t& Battler::recycle_item() { return battle->recycle_items[own_side()][pokemon_index]; }

bool Battler::can_consume_berry() { return !battle->check_opposing_ability("UNNERVE"_h, index); }

bool Battler::can_consume_pinch_berry(bool check_gluttony) {
  if (!can_consume_berry()) return false;
  if (hp <= totalhp / 4) return true;
  return hp <= totalhp / 2 && (!check_gluttony || has_active_ability("GLUTTONY"_h));
}

// pbRemoveItem. permanent: gone after the battle too (not for Knock Off).
// IF then takes another of the same item from the Bag, if there is one, so
// the Pokémon holds a new one after the battle. Upstream does that for the
// foe's items as well, out of the player's Bag; here only for the player's.
void Battler::remove_item(bool permanent) {
  effects[ChoiceBand] = -1;
  if (item) effects[Unburden] = 1;
  if (permanent && item == initial_item()) {
    if (item && owned_by_player() && battle->peer && battle->peer->has_item(item))
      battle->peer->consume_item(item);
    else
      initial_item() = 0;
  }
  set_item(0);
}

bool& Battler::belched() const { return battle->belch[own_side()][pokemon_index]; }

// pbConsumeItem. No Pokémon in the game has Symbiosis.
void Battler::consume_item(bool recoverable, bool belch) {
  if (recoverable) {
    recycle_item() = item;
    effects[PickupItem] = static_cast<int32_t>(item);
    effects[PickupUse] = ++battle->pickup_use;
  }
  if (belch && battle->item_is_berry(item)) belched() = true;
  remove_item();
}

// pbHeldItemTriggered: an item that did its work is used up.
void Battler::held_item_triggered(uint32_t item_used, bool own_item) {
  (void)item_used;  // Cheek Pouch isn't in scope
  if (own_item) consume_item();
}

// item_to_use: someone else's item (Bug Bite, Fling); 0 = the held one.
void Battler::held_item_trigger_check(uint32_t item_to_use) {
  if (fainted()) return;
  if (!item_to_use && !item_active()) return;
  item_hp_heal_check(item_to_use);
  item_status_cure_check(item_to_use);
  item_end_of_move_check(item_to_use);
  if (item_to_use) item_on_hit_berry(item_to_use, *this, true);
}

void Battler::item_hp_heal_check(uint32_t item_to_use) {
  if (!item_to_use && !item_active()) return;
  const uint32_t itm = item_to_use ? item_to_use : item;
  if (item_hp_heal(itm, *this, item_to_use != 0))
    held_item_triggered(itm, !item_to_use);
  else if (!item_to_use)
    item_terrain_check();
}

void Battler::item_status_cure_check(uint32_t item_to_use) {
  if (fainted()) return;
  if (!item_to_use && !item_active()) return;
  const uint32_t itm = item_to_use ? item_to_use : item;
  if (item_status_cure(itm, *this, item_to_use != 0)) held_item_triggered(itm, !item_to_use);
}

void Battler::item_end_of_move_check(uint32_t item_to_use) {
  if (fainted()) return;
  if (!item_to_use && !item_active()) return;
  const uint32_t itm = item_to_use ? item_to_use : item;
  if (item_end_of_move(itm, *this, item_to_use != 0) || item_stat_restore(itm, *this, item_to_use != 0))
    held_item_triggered(itm, !item_to_use);
}

void Battler::item_stat_restore_check() {
  if (fainted() || !item_active()) return;
  if (item_stat_restore(item, *this, false)) held_item_triggered(item);
}

void Battler::item_terrain_check() {
  if (item_active() && item_terrain_stat_boost(*this)) held_item_triggered(item);
}

void Battler::item_intimidated_check() {
  if (item_active() && item_on_intimidated(*this)) held_item_triggered(item);
}

}  // namespace pif::battle
