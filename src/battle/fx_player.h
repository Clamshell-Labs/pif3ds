#pragma once
#include <cstdint>
#include <vector>

#include "battle/fx_pack.h"

// Plays one of the game's battle animations (PBAnimationPlayerX): where every
// picture is at each moment, for the screen to draw. The PC's view is 256x192
// of our pixels, ours 400x240, so places between the two Pokémon are stretched
// to where ours stand; no picture is.
namespace pif::battle {

struct FxPoint {
  float x = 0, y = 0;
};

// Something to draw, its middle at (x, y).
struct FxSprite {
  int battler = -1;   // >= 0: this battler's picture; otherwise the sheet's cell `pattern`
  int pattern = 0;
  float x = 0, y = 0, zoom_x = 1, zoom_y = 1, angle = 0;  // degrees, anticlockwise
  bool mirror = false;
  int opacity = 255, blend = 0;
  uint32_t tint = 0;  // 0xRRGGBBAA blended over it
  uint32_t light = 0, shade = 0;  // 0xRRGGBB added to it, and taken away
  int z = 0;
};

// What fills the screen behind (or in front of) the Pokémon.
struct FxPlane {
  int picture = kNoFx;   // kNoFx: the colour alone
  float ox = 0, oy = 0;  // PC pixels, as RGSS has them: the picture moves the other way
  float opacity = 0;
  float color[4] = {};
};

struct FxSound {
  uint32_t key = 0;  // 0: cry of `battler`
  int volume = 100, pitch = 100;
};

class FxPlayer {
 public:
  static constexpr int kTicks = 3;  // frames of ours to one of its own: 20 a second

  static constexpr int kPlaces = 6;  // kMaxBattlers

  // place: the middle of each battler's picture (of battlers 0 and 1 at least). target < 0: nobody. swapped: FxPack::move.
  bool start(const FxPack& pack, int anim, int user, int target, bool swapped, const FxPoint place[kPlaces]);
  void stop() { anim_ = FxAnim(), playing_ = false; }
  // The next 60th of a second; false once it is over.
  bool step();

  bool playing() const { return playing_; }
  const FxAnim& anim() const { return anim_; }
  // Back to front. Battlers that take part and aren't in here are hidden.
  const std::vector<FxSprite>& sprites() const { return sprites_; }
  // Its picture is among the sprites, from the first step on.
  bool takes_part(int battler) const { return playing_ && tick_ > 0 && (battler == role_[0] || battler == role_[1]); }
  const FxPlane& back() const { return planes_[0]; }
  const FxPlane& front() const { return planes_[1]; }
  int cry() const { return cry_; }  // whose cry sound 0 is
  // Sounds that start with this step.
  const std::vector<FxSound>& sounds() const { return sounds_; }

 private:
  void show(int frame);
  void time(int frame);

  FxAnim anim_;
  bool playing_ = false;
  int tick_ = 0, role_[2] = {-1, -1}, cry_ = -1;
  FxPoint place_[2], home_[2];
  FxPlane planes_[2], old_[2];
  std::vector<FxSprite> sprites_;
  std::vector<FxSound> sounds_;
};

}  // namespace pif::battle
