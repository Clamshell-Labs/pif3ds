#pragma once
#include <cstdint>

// Poké Balls in $BallTypes order: the index is what Pokemon::ball stores.
namespace pif::mon {

int ball_count();
uint32_t ball_at(int i);        // the item's symbol hash, 0 = no such ball
int ball_index(uint32_t item);  // -1 = not one of them

}  // namespace pif::mon
