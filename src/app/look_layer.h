#pragma once
#include <citro2d.h>

#include "world/wear.h"

namespace pif::app {

// The player as dressed, from wear.pak: sheets and portraits composed when
// first needed and kept in one texture.
class LookLayer {
 public:
  ~LookLayer();
  bool init(const char* path, const world::WearData* wear, Arena& arena);
  bool ok() const { return ready_; }
  void next_frame() { ++clock_; }
  // Composes one of the look's other sheets, so getting on a bike or running
  // doesn't wait for it. Call it once a frame.
  void prepare(const world::Look& look);
  // As gfx::CharTexture::draw. False if there is no picture: draw something else.
  bool draw(const world::Look& look, world::LookPainter::Action a, int pattern, int dir, float foot_x, float foot_y,
            int bush_px, uint8_t opacity, int clip_top_px, float depth = 0.5f);
  // The trainer from the front, at a whole-number scale.
  bool portrait(const world::Look& look, float x, float y, int scale, float depth);

  // See ui::Painter::wallpaper.
  bool wallpaper(int n, bool whole, float x, float y, float depth);
  // See LookPainter::hat.
  const Picture* hat(uint32_t id) { return ready_ ? painter_.hat(id) : nullptr; }

 private:
  static constexpr int kTex = 512, kCell = world::LookPainter::kSheet;
  static constexpr int kAcross = kTex / kCell, kSlots = kAcross * kAcross;
  struct Slot {
    world::Look look;
    world::LookPainter::Action action = world::LookPainter::Walk;
    bool used = false, drawable = false;
    uint32_t last = 0;
  };
  struct Wall {
    C3D_Tex tex{};
    int n = -1, w = 0, h = 0;
    bool whole = false;
    uint32_t last = 0;
  };
  Wall walls_[2];  // made when a PC is first opened

  const Slot* find(const world::Look& look, world::LookPainter::Action a) const;
  const Slot* get(const world::Look& look, world::LookPainter::Action a);

  world::LookPainter painter_;
  C3D_Tex tex_{};
  bool ready_ = false;
  uint32_t clock_ = 2;
  Slot slots_[kSlots];
};

}  // namespace pif::app
