#pragma once
#include <citro2d.h>

#include <cstdint>

#include "app/look_layer.h"
#include "mon/mon_data.h"
#include "mon/sprite_pack.h"
#include "ui/screen.h"

namespace pif::app {

// Battler textures, least recently used first out (FEASIBILITY section 4):
// 48 slots of 128x128 RGBA8 (3 MB), filled from mons.pak on demand. A full PC
// box, the party and the held Pokémon (37) have to fit at once.
class BattlerCache : public ui::SpriteSource {
 public:
  static constexpr int kSlots = 48;
  static constexpr int kTexPx = 128;

  bool init(mon::SpritePack* pack, const mon::MonData* data);
  void shutdown();
  // Handle for the sprite (loads it on a miss), or -1 if the pack lacks it.
  int battler(uint16_t body, uint16_t head, uint8_t pick = 0, uint8_t shiny = 0) override;
  int battler_in_hat(uint16_t body, uint16_t head, uint8_t pick, uint8_t shiny, const mon::Hat& hat) override;
  void set_hats(LookLayer* hats) { hats_ = hats; }
  bool loaded(uint16_t body, uint16_t head, uint8_t pick = 0, uint8_t shiny = 0) override;
  ui::Rect bounds(int handle) override;
  const char* author(uint16_t body, uint16_t head, uint8_t pick = 0) override;
  int alternates(uint16_t body, uint16_t head, uint8_t* picks, int max) override;
  C2D_Image image(int handle);
  C3D_Tex* texture(int handle) { return &tex_[handle < 0 || handle >= kSlots ? 0 : handle]; }

 private:
  struct Slot {
    uint32_t key = 0xFFFFFFFF;
    uint8_t pick = 0, shiny = 0;
    mon::Hat hat;
    uint32_t used = 0;
    ui::Rect box{0, 0, 96, 96};
  };
  bool load(uint16_t body, uint16_t head, uint8_t pick);
  mon::SpritePack* pack_ = nullptr;
  LookLayer* hats_ = nullptr;
  const mon::MonData* data_ = nullptr;  // the egg pictures
  C3D_Tex tex_[kSlots] = {};
  Tex3DS_SubTexture sub_{};
  Slot slots_[kSlots];
  uint32_t clock_ = 0;
  bool ready_ = false;
  mon::IndexedSprite scratch_;
};

}  // namespace pif::app
