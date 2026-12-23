#include "world/mart.h"

#include "core/symbol.h"

namespace pif::world {

namespace {
// GameData::Item field_use / type codes (010_Data/002_PBS data/006_Item.rb).
constexpr uint8_t kFieldUseTM = 3, kFieldUseHM = 4;
constexpr uint8_t kTypeBall = 3, kTypeSnagBall = 4, kTypeKeyItem = 6;
}  // namespace

bool item_important(const ScriptData& items, uint32_t item) {
  ScriptData::ItemInfo info;
  if (!items.item_info(item, &info)) return false;
  if (info.type == kTypeKeyItem || info.field_use == kFieldUseTM || info.field_use == kFieldUseHM) return true;
  // UNTOSSABLE_ITEMS
  static const uint32_t kUntossable[3] = {symbol_hash("PINKANBERRY"), symbol_hash("DYNAMITE"), symbol_hash("TM00")};
  for (uint32_t h : kUntossable)
    if (h == item) return true;
  return false;
}

bool item_is_poke_ball(const ScriptData& items, uint32_t item) {
  ScriptData::ItemInfo info;
  return items.item_info(item, &info) && (info.type == kTypeBall || info.type == kTypeSnagBall);
}

int item_price(const ScriptData& items, uint32_t item) {
  ScriptData::ItemInfo info;
  return items.item_info(item, &info) ? static_cast<int>(info.price) : 0;
}

int mart_price(const GameState& gs, const ScriptData& items, uint32_t item) {
  for (int i = 0; i < gs.mart_price_count; ++i)
    if (gs.mart_prices[i].item == item) return gs.mart_prices[i].price;
  return item_price(items, item);
}

bool item_can_sell(const ScriptData& items, uint32_t item) {
  return item_price(items, item) > 0 && !item_important(items, item);
}

int mart_filter_stock(const GameState& gs, const ScriptData& items, uint32_t* stock, int n) {
  int out = 0;
  for (int i = 0; i < n; ++i) {
    ScriptData::ItemInfo info;
    if (!items.item_info(stock[i], &info)) continue;  // GameData::Item.get would raise
    if (item_important(items, stock[i]) && gs.item_quantity(stock[i]) > 0) continue;
    stock[out++] = stock[i];
  }
  return out;
}

int mart_max_buy(const GameState& gs, const ScriptData& items, uint32_t item) {
  const int price = mart_price(gs, items, item);
  if (gs.money < price) return 0;
  if (item_important(items, item)) return 1;
  int n = price <= 0 ? kBagMaxPerSlot : gs.money / price;
  if (n > kBagMaxPerSlot) n = kBagMaxPerSlot;
  return n;
}

MartResult mart_buy(GameState& gs, const ScriptData& items, uint32_t item, int qty, bool* bonus) {
  if (bonus) *bonus = false;
  if (qty <= 0) return MartResult::Nothing;
  if (item_important(items, item)) qty = 1;
  const int64_t price = static_cast<int64_t>(mart_price(gs, items, item)) * qty;
  if (gs.money < price) return MartResult::NoMoney;
  if (!gs.add_item(item, qty)) return MartResult::NoRoom;
  gs.money = static_cast<int32_t>(gs.money - price);
  if (qty >= 10 && item_is_poke_ball(items, item)) {
    const uint32_t premier = symbol_hash("PREMIERBALL");
    ScriptData::ItemInfo info;
    if (items.item_info(premier, &info) && gs.add_item(premier, 1) && bonus) *bonus = true;
  }
  gs.touch();
  return MartResult::Done;
}

MartResult mart_sell(GameState& gs, const ScriptData& items, uint32_t item, int qty, int* paid) {
  if (paid) *paid = 0;
  if (!item_can_sell(items, item)) return MartResult::CantSell;
  if (qty <= 0 || qty > gs.item_quantity(item)) return MartResult::Nothing;
  const int total = mart_price(gs, items, item) / 2 * qty;
  if (!gs.add_item(item, -qty)) return MartResult::Nothing;
  gs.money += total;
  if (gs.money > 999999) gs.money = 999999;  // Settings::MAX_MONEY
  if (paid) *paid = total;
  gs.touch();
  return MartResult::Done;
}

}  // namespace pif::world
