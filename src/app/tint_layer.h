#pragma once
#include <citro2d.h>

#include "world/day_tone.h"

namespace pif::app {

// The day and night tint. What is drawn between begin() and end() goes to a
// picture in video memory first, and from there to the screen through the
// GPU's colour stages, which do the game's sum on every pixel (sprite.frag in
// mkxp-z). By day, with no tone, nothing is in between.
class TintLayer {
 public:
  ~TintLayer() { shutdown(); }
  void shutdown();
  void begin(C3D_RenderTarget* screen, const world::DayTone& tone);
  void end(C3D_RenderTarget* screen);

 private:
  static constexpr int kW = 512, kH = 256;  // holds 400 x 240
  bool ready();
  C3D_Tex tex_ = {};
  C3D_RenderTarget* target_ = nullptr;
  bool failed_ = false, on_ = false;
  world::DayTone tone_;
};

}  // namespace pif::app
