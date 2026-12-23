#pragma once
#include <citro2d.h>

#include <cstdint>

#include "world/charset.h"

namespace pif::gfx {

// Draws frame (pattern, dir) of the sheet at s in a texture; see CharTexture::draw.
void draw_frame(C3D_Tex* tex, const world::SheetInfo& s, int pattern, int dir, float foot_x, float foot_y, int bush_px,
                uint8_t opacity, int clip_top_px, float depth = 0.5f);

// GPU copy of a character atlas; draws single frames of its sheets.
class CharTexture {
 public:
  // Like TilemapRenderer: load() = begin() + upload everything.
  bool load(const world::CharAtlas& atlas);
  bool begin(const world::CharAtlas& atlas);
  bool upload(int max_rows);
  bool ready() const { return !loaded_ || uploaded_rows_ >= tex_h_; }
  int pending_rows() const { return loaded_ ? tex_h_ - uploaded_rows_ : 0; }
  void unload();
  bool loaded() const { return loaded_; }

  // Draws frame (pattern, dir) of a sheet with its bottom-centre at
  // (foot_x, foot_y) screen pixels (Sprite_Character: ox = w/2, oy = h).
  // bush_px > 0 draws the bottom rows translucent (BushBitmap).
  // clip_top_px: rows hidden from the top (a door frame in front, D-059).
  void draw(int sheet, int pattern, int dir, float foot_x, float foot_y, int bush_px = 0, uint8_t opacity = 255,
            int clip_top_px = 0) const;
  int frame_h(int sheet) const;
  int sheet_count() const { return atlas_ ? atlas_->sheet_count() : 0; }

 private:
  const world::CharAtlas* atlas_ = nullptr;
  mutable C3D_Tex tex_{};
  bool loaded_ = false;
  int tex_h_ = 0, uploaded_rows_ = 0;
};

}  // namespace pif::gfx
