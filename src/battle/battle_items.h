#pragma once
#include <cstdint>

// Items a Bag offers in battle besides Poké Balls (GameData::Item#battle_use).
namespace pif::battle {

enum class ItemTarget : uint8_t { None, Pokemon, Move, Battler, Direct };

enum class ItemPocket : uint8_t { Medicine, Status, Battle, Balls };

int battle_item_count();
uint32_t battle_item_at(int i);  // in the order the Bag lists them
ItemTarget battle_item_target(uint32_t item);  // None: no use in battle
ItemPocket battle_item_pocket(uint32_t item);
bool battle_item_kept(uint32_t item);          // not used up (the flutes)

}  // namespace pif::battle
