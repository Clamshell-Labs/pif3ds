#pragma once
#include <citro2d.h>

#include "core/pack.h"
#include "world/map_anims.h"

namespace pif::app {

// Draws world::MapAnim: the pictures of each animation in use, cut out of its
// file in data.pak PICT into one texture.
class AnimLayer {
 public:
  ~AnimLayer();
  // Loads the two that come up while the player walks ahead of time.
  void init(const PackRecord& pict, const world::AnimData* data);
  void next_frame() { ++clock_; }
  // Its middle at (x, y) on the top screen.
  void draw(int id, const world::MapAnimInfo& info, int frame, int x, int y);

 private:
  static constexpr int kCache = 6, kPictures = 16;
  struct Entry {
    int id = 0;  // 0 = free
    uint32_t used = 0;
    bool ok = false;
    int count = 0;
    uint8_t pattern[kPictures] = {};
    C3D_Tex tex{};
    Tex3DS_SubTexture sub[kPictures] = {};
  };
  const Entry* get(int id, const world::MapAnimInfo& info);
  bool load(Entry& e, const world::MapAnimInfo& info);

  PackRecord rec_;
  Entry cache_[kCache];
  uint32_t clock_ = 2;
};

}  // namespace pif::app
