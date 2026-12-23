#pragma once
#include <cstddef>
#include <cstdint>

#include "world/game_state.h"
#include "world/script.h"

// Poké Mart rules (016_UI/020_UI_PokeMart.rb: PokemonMartAdapter,
// PokemonMartScreen#pbBuyScreen / #pbSellScreen), without the scene. The
// touch screen (screens/mart) shows the lists and calls these.
namespace pif::world {

constexpr int kBagMaxPerSlot = 999;  // Settings::BAG_MAX_PER_SLOT

// GameData::Item#is_important?: key items, TMs, HMs and the untossable ones.
bool item_important(const ScriptData& items, uint32_t item);
bool item_is_poke_ball(const ScriptData& items, uint32_t item);
int item_price(const ScriptData& items, uint32_t item);  // buying price
int mart_price(const GameState& gs, const ScriptData& items, uint32_t item);  // with the clerk's setPrice
// Upstream's canSell?: a price and not important. Sale price is half.
bool item_can_sell(const ScriptData& items, uint32_t item);

// pbPokemonMart's stock filter: important items already in the Bag go.
int mart_filter_stock(const GameState& gs, const ScriptData& items, uint32_t* stock, int n);

// How many the player can buy (1 for important items; 0 = not enough money).
int mart_max_buy(const GameState& gs, const ScriptData& items, uint32_t item);

enum class MartResult : uint8_t { Done, NoMoney, NoRoom, CantSell, Nothing };

// Buys qty, pays, and adds the Premier Ball for 10+ Poké Balls. text gets
// what the clerk says next ("Here you are! Thank you!" and so on);
// *bonus is set when a Premier Ball was thrown in.
MartResult mart_buy(GameState& gs, const ScriptData& items, uint32_t item, int qty, bool* bonus);
// Sells qty for half the price each; *paid gets the amount.
MartResult mart_sell(GameState& gs, const ScriptData& items, uint32_t item, int qty, int* paid);

}  // namespace pif::world
