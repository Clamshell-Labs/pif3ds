#include "world/cards.h"

#include "world/world.h"

namespace pif::world {

namespace {
uint32_t rd16(const uint8_t* p) { return p[0] | static_cast<uint32_t>(p[1]) << 8; }
uint32_t rd32(const uint8_t* p) { return rd16(p) | rd16(p + 2) << 16; }
}  // namespace

void CardData::load(const PackRecord& r) {
  rec_ = r;
  count_ = r && r.size >= 4 && 4 + 16 * rd16(r.data) <= r.size ? static_cast<int>(rd16(r.data)) : 0;
}

bool CardData::get(int i, Card* out) const {
  if (i < 0 || i >= count_) return false;
  const uint8_t* p = rec_.data + 4 + 16 * i;
  const uint32_t name = rd32(p + 12);
  *out = {rd32(p), rd32(p + 4), static_cast<uint16_t>(rd16(p + 8)),
          name < rec_.size ? reinterpret_cast<const char*>(rec_.data + name) : ""};
  return true;
}

const char* CardData::name(uint32_t key) const {
  Card c;
  for (int i = 0; get(i, &c); ++i)
    if (c.key == key) return c.name;
  return "";
}

// purchaseCardBackground, and prompt_flag_purchase for one card only. The
// app's screen does the rest and answers through finish_game.
bool World::sell_cards(Interpreter& in, int price, uint32_t only) {
  if (game_pending_) return true;
  GameState& gs = *gs_;
  game_req_ = GameRequest{};
  game_req_.kind = GameRequest::Kind::Cards;
  game_req_.price = price;
  const uint32_t city = static_cast<uint32_t>(gs.variable(291));
  if (only) {
    game_req_.cards[game_req_.card_count++] = only;
  } else if (scripts_) {
    CardData::Card c;
    for (int i = 0; scripts_->cards().get(i, &c) && game_req_.card_count < GameRequest::kMaxCards; ++i) {
      if (c.needs == CardData::kGallery || gs.has_card(c.key) || (c.needs && !gs.switch_on(c.needs))) continue;
      if (c.city && c.city != (city ? city : symbol_hash("PEWTER"))) continue;
      game_req_.cards[game_req_.card_count++] = c.key;
    }
  }
  if (!game_req_.card_count) {
    show_message("There are no more Trainer Card backgrounds available for purchase!", false);
    msg_owner_ = &in;
    in.await_message(Interpreter::Await::Fixed, 0);
    return false;
  }
  game_accepted_ = false;
  game_pending_ = true;
  game_taken_ = false;
  game_owner_ = &in;
  in.await_message(Interpreter::Await::Choice);
  return false;
}

}  // namespace pif::world
