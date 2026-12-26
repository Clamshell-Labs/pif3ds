#pragma once
#include <citro2d.h>

#include "app/look_layer.h"
#include "app/picture_layer.h"

#include <cstdint>

#include "app/battler_cache.h"
#include "ui/painter.h"

namespace pif::app {

// ui::Painter over citro2d, with the TextCache of docs/TOUCH_UI.md 7.3:
// parsed C2D_Text kept by string hash in a fixed table over one buffer.
// Cleared when full and whenever the bottom screen changes screen.
class C2dPainter : public ui::Painter {
 public:
  static constexpr int kTextSlots = 128;

  void init(BattlerCache* battlers);
  void shutdown();
  void clear_text();
  // The launch screen logo (data.pak LOGO, D-061): u16 w, u16 h, RGBA8 rows.
  bool load_logo(const uint8_t* rec, uint32_t size);

  void rect(float x, float y, float w, float h, uint32_t rgba, float depth) override;
  void text(float x, float y, const char* s, float scale, uint32_t rgba, ui::Align a, float depth) override;
  float text_width(const char* s, float scale) override;
  void battler(int handle, float x, float y, float scale, bool mirror, float depth) override;
  void battler_shape(int handle, float x, float y, float scale, float depth) override;
  void battler_part(int handle, float x, float y, int sx, int sy, int sw, int sh, bool mirror, float depth) override;
  bool picture_size(ui::Picture which, int* w, int* h) override;
  void picture(ui::Picture which, float x, float y, float depth) override;
  void art(ui::Art a, float x, float y, int sx, int sy, int sw, int sh, bool mirror, float depth) override;
  // data.pak GART: loaded while a Game Corner game is open (about 1 MB of textures).
  bool load_art(const uint8_t* rec, uint32_t size);
  void unload_art();
  void set_pictures(PictureLayer* p) { pictures_ = p; }
  bool still_part(uint32_t name, float x, float y, int sx, int sy, int sw, int sh, float depth) override;
  void set_looks(LookLayer* l) { looks_ = l; }
  bool wallpaper(int n, bool whole, float x, float y, float depth) override {
    return looks_ && looks_->wallpaper(n, whole, x, y, depth);
  }
  bool player_front(const world::Look& look, float x, float y, int scale, float depth) override {
    return looks_ && looks_->portrait(look, x, y, scale, depth);
  }
  bool player_walk(const world::Look& look, int pattern, int dir, float x, float y, float depth) override {
    return looks_ && looks_->draw(look, world::LookPainter::Walk, pattern, dir, x, y, 0, 255, 0, depth);
  }
  bool has_pixmap(uint64_t key) override;
  void put_pixmap(uint64_t key, const ui::px::Image& img) override;
  void drop_pixmaps() override;
  void pixmap(uint64_t key, float x, float y, float depth) override;
  // ui.pak (D-062): the Power Green pixel fonts, used while the UI style asks for them.
  bool load_ui_pack(const uint8_t* data, size_t size);

 private:
  PictureLayer* pictures_ = nullptr;
  LookLayer* looks_ = nullptr;
  const C2D_Text* get(const char* s);
  static u32 col(uint32_t rgba) {
    return C2D_Color32(rgba >> 24, (rgba >> 16) & 0xFF, (rgba >> 8) & 0xFF, rgba & 0xFF);
  }

  struct Glyph {
    uint32_t cp;
    Tex3DS_SubTexture sub;
    int8_t ox, oy;
    uint8_t adv, w;
  };
  struct PixFont {
    C3D_Tex tex{};
    Glyph* glyphs = nullptr;
    int count = 0, size = 0;
    bool ok = false;
  };
  bool load_font(PixFont& f, const uint8_t* rec, uint32_t size);
  const PixFont* pixel_font(float scale) const;
  const Glyph* glyph(const PixFont& f, uint32_t cp) const;
  float pix_width(const PixFont& f, const char* s) const;
  void pix_text(const PixFont& f, float x, float y, const char* s, uint32_t rgba, ui::Align a, float depth);

  struct Slot {
    uint64_t key = 0;
    C3D_Tex tex{};
    Tex3DS_SubTexture sub{};
    uint32_t used = 0;
    bool live = false;
  };
  static constexpr int kPixSlots = 48;
  Slot slots_[kPixSlots];
  uint32_t use_clock_ = 0;
  PixFont fonts_[2];

  BattlerCache* battlers_ = nullptr;
  C2D_TextBuf buf_ = nullptr;
  C2D_TextBuf measure_ = nullptr;
  uint32_t keys_[kTextSlots] = {};
  C2D_Text texts_[kTextSlots] = {};
  int used_ = 0;
  C3D_Tex logo_tex_{};
  Tex3DS_SubTexture logo_sub_{};
  bool has_logo_ = false;
  C3D_Tex art_[static_cast<int>(ui::Art::Count)] = {};
  int art_count_ = 0;
};

}  // namespace pif::app
