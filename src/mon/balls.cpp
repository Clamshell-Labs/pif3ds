#include "mon/balls.h"

#include "core/symbol.h"
#include "mon/pokemon.h"

namespace pif::mon {

namespace {
// $BallTypes order up to the Sport Ball: the index is what Pokemon::ball
// stores.
constexpr uint32_t kBalls[] = {
    symbol_hash("POKEBALL"),    symbol_hash("GREATBALL"),
    symbol_hash("SAFARIBALL"),  symbol_hash("ULTRABALL"),
    symbol_hash("MASTERBALL"),  symbol_hash("NETBALL"),
    symbol_hash("DIVEBALL"),    symbol_hash("NESTBALL"),
    symbol_hash("REPEATBALL"),  symbol_hash("TIMERBALL"),
    symbol_hash("LUXURYBALL"),  symbol_hash("PREMIERBALL"),
    symbol_hash("DUSKBALL"),    symbol_hash("HEALBALL"),
    symbol_hash("QUICKBALL"),   symbol_hash("CHERISHBALL"),
    symbol_hash("FASTBALL"),    symbol_hash("LEVELBALL"),
    symbol_hash("LUREBALL"),    symbol_hash("HEAVYBALL"),
    symbol_hash("LOVEBALL"),    symbol_hash("FRIENDBALL"),
    symbol_hash("MOONBALL"),    symbol_hash("SPORTBALL"),
    symbol_hash("ROCKETBALL"), // after a gap upstream, so its index differs,
                               // like those of the balls below
    symbol_hash("GENDERBALL"),  symbol_hash("TRADEBALL"),
    symbol_hash("ABILITYBALL"), symbol_hash("VIRUSBALL"),
    symbol_hash("SHINYBALL"),   symbol_hash("PERFECTBALL"),
};
static_assert(kBalls[kRocketBall] == symbol_hash("ROCKETBALL") &&
              kBalls[kVirusBall] == symbol_hash("VIRUSBALL"));
constexpr int kBallCount = sizeof(kBalls) / sizeof(kBalls[0]);
} // namespace

int ball_count() { return kBallCount; }
uint32_t ball_at(int i) { return i >= 0 && i < kBallCount ? kBalls[i] : 0; }

int ball_index(uint32_t item) {
  for (int i = 0; i < kBallCount; ++i)
    if (kBalls[i] == item)
      return i;
  return -1;
}

} // namespace pif::mon
