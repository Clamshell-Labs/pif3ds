#pragma once
#include <cstdint>

#include "battle/fx_player.h"

// A Poké Ball thrown at a wild Pokémon (PokeballThrowCaptureAnimation), at
// three of our frames to one of the game's: it flies in from the player's
// corner, takes the Pokémon in, drops to the ground and shakes.
namespace pif::screens {

class BallThrow {
 public:
  struct Pose {
    float x = 0, y = 0;    // the ball's middle
    int turn = 0;          // which of its eight pictures
    bool open = false;
    bool ball = true;      // whether it shows
    int window = 96;       // how much of the Pokémon's picture shows: 96 all, 0 nothing
  };
  struct Sound {
    const char* name = nullptr;  // in Audio/SE, nullptr = none
    int volume = 100;
  };

  // shakes: 4 = caught. to: the middle of the Pokémon; ground: where the ball comes to rest.
  void start(uint32_t ball, int shakes, bool critical, battle::FxPoint to, float ground);
  void clear() { ball_ = 0; }

  uint32_t ball() const { return ball_; }  // the item, 0 = nothing thrown
  bool caught() const { return ball_ && caught_; }
  int frames() const { return done() + (caught_ ? 30 : 20); }
  Pose at(int frame) const;
  Sound sound(int frame) const;  // the one that starts with this frame

 private:
  int done() const;  // when it opens again, or clicks shut

  uint32_t ball_ = 0;
  int shakes_ = 0;
  bool caught_ = false;
  battle::FxPoint to_;
  float ground_ = 0;
};

}  // namespace pif::screens
