#pragma once
#include <citro2d.h>

#include "core/pack.h"
#include "world/backdrop.h"

namespace pif::app {

// Draws what world::Backdrop puts behind a map and over it, from the files in
// data.pak PICT, repeated over the top screen.
class BackdropLayer {
 public:
  ~BackdropLayer();
  void init(const PackRecord& pict) { rec_ = pict; }
  void next_frame() { ++clock_; }
  // cam: the top screen's corner on this map, in pixels.
  void draw_behind(const world::Backdrop& b, int cam_x, int cam_y);
  void draw_over(const world::Backdrop& b, int cam_x, int cam_y);

 private:
  static constexpr int kCache = 4;
  struct Entry {
    uint32_t name = 0;  // 0 = free
    int hue = 0;
    uint32_t used = 0;
    bool ok = false;
    int w = 0, h = 0;
    C3D_Tex tex{};
    Tex3DS_SubTexture sub{};
  };
  const Entry* get(uint32_t name, int hue, bool halve);
  bool load(Entry& e, uint32_t name, int hue, bool halve);
  void tile(const Entry& e, float x, float y, float scale, float alpha, float dark);
  void draw_fog(const world::Fog& f, const world::Backdrop& b, int cam_x, int cam_y);

  PackRecord rec_;
  Entry cache_[kCache];
  uint32_t clock_ = 0;
};

}  // namespace pif::app
