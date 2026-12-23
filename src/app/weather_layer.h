#pragma once
#include <citro2d.h>

#include "core/pack.h"
#include "world/weather.h"

namespace pif::app {

// Draws world::WeatherFx on the top screen with the pictures of data.pak WTHR.
class WeatherLayer {
 public:
  ~WeatherLayer();
  void init(const PackRecord& wthr);
  void update(world::Weather type, int power, int cam_x, int cam_y);
  void draw(int cam_x, int cam_y);
  void tone(int* r, int* g, int* b) const { fx_.tone(r, g, b); }
  uint8_t flash() const { return fx_.flash(); }

 private:
  static constexpr int kCount = static_cast<int>(world::WeatherArt::Count);
  bool load();  // the textures, at the first weather

  PackRecord rec_;
  C3D_Tex tex_[kCount] = {};
  Tex3DS_SubTexture sub_[kCount] = {};
  uint16_t w_[kCount] = {}, h_[kCount] = {};
  int loaded_ = 0;
  bool tried_ = false;
  world::WeatherFx fx_;
};

}  // namespace pif::app
