#pragma once
#include <citro2d.h>

#include "core/pack.h"
#include "world/pictures.h"

namespace pif::app {

// A file in data.pak PICT by its name's symbol hash, or nullptr.
const uint8_t* find_picture(const PackRecord& pict, uint32_t name, uint32_t* size);

// Draws world::Pictures on the top screen, from the files in data.pak PICT.
class PictureLayer {
 public:
  ~PictureLayer() { unload(); }
  void init(const PackRecord& pict);
  void draw(const world::Pictures& pictures);
  // For the menus: a picture at half size, or a piece of it (sw = 0: all).
  bool draw_part(uint32_t name, float x, float y, int sx, int sy, int sw, int sh, float depth);
  // Once a frame, before anything draws.
  void next_frame();

 private:
  static constexpr int kCache = 14;  // the nightmare flips through ten, the Trainer Card has eight at once
  struct Entry {
    uint32_t name = 0;  // 0 = free
    uint32_t used = 0;
    bool ok = false;
    float w = 0, h = 0;          // the file's size
    float pad_x = 0, pad_y = 0;  // texels around the picture (see Fit::Extend)
    float texel = 1;             // file pixels per texel
    C3D_Tex tex{};
    Tex3DS_SubTexture sub{};
  };
  const Entry* get(uint32_t name, float zoom);
  bool load(Entry& e, uint32_t name, float zoom);
  void unload();

  PackRecord rec_;
  Entry cache_[kCache];
  uint32_t clock_ = 0;
  bool any_ = false;
  int idle_ = 0;
};

}  // namespace pif::app
