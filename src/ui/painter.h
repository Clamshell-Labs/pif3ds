#pragma once
#include <cstdint>

// Drawing interface the UI uses (docs/TOUCH_UI.md 7.3): citro2d on the 3DS,
// a recording painter in host tests. Colours are 0xRRGGBBAA.
namespace pif::world {
struct Look;
}

namespace pif::ui {

namespace px {
struct Image;
}

enum class Align : uint8_t { Left, Center, Right };

// Whole images the app loaded from the packs, drawn at 1x.
enum class Picture : uint8_t { TitleLogo };

// The Game Corner's art (data.pak GART, D-075), in the exporters' order.
enum class Art : uint8_t {
  SlotBg, SlotIcons, SlotShade, SlotDigits, SlotLights, SlotLine1, SlotLine2, SlotLine3a, SlotLine3b,
  SlotInsert, SlotPress, SlotStop, SlotWin, SlotLose, SlotBonus,
  FlipBoard, FlipTiles, FlipCursor, FlipMemo, FlipDigits, FlipSmall, FlipExplosion, FlipSparks,
  Count
};

class Painter {
 public:
  virtual ~Painter() = default;
  virtual void rect(float x, float y, float w, float h, uint32_t rgba, float depth = 0.5f) = 0;
  virtual void text(float x, float y, const char* s, float scale, uint32_t rgba, Align a = Align::Left,
                    float depth = 0.5f) = 0;
  virtual float text_width(const char* s, float scale) = 0;
  // A battler texture handed out by a SpriteSource; scale 1 = 96 px.
  // Battlers are only drawn at whole-number scales (1x, 2x) so every art
  // pixel stays a square of screen pixels; the painter rounds others.
  virtual void battler(int handle, float x, float y, float scale, bool mirror, float depth = 0.5f) = 0;
  // Its outline (the fusion quiz): mostly white, the drawing barely shows through.
  virtual void battler_shape(int handle, float x, float y, float scale, float depth = 0.5f) {
    battler(handle, x, y, scale, false, depth);
  }
  // Part of a battler at 1x: source rows/columns [sx, sx+sw) x [sy, sy+sh) drawn
  // at (x, y). Used for icons (a crop, never a shrink) and for the send-out
  // and faint animations (a reveal, never a zoom).
  virtual void battler_part(int handle, float x, float y, int sx, int sy, int sw, int sh, bool mirror,
                            float depth = 0.5f) {
    (void)sx, (void)sy, (void)sw, (void)sh;
    battler(handle, x, y, 1.0f, mirror, depth);
  }

  // Size of a loaded picture; false if the packs lack it.
  virtual bool picture_size(Picture, int* w, int* h) {
    *w = *h = 0;
    return false;
  }
  virtual void picture(Picture, float x, float y, float depth = 0.5f) { (void)x, (void)y, (void)depth; }

  // One of the game's own pictures (data.pak PICT) at half size, by the symbol
  // hash of its name; false if the packs lack it. _part: a piece of it.
  virtual bool still(uint32_t name, float x, float y, float depth) { return still_part(name, x, y, 0, 0, 0, 0, depth); }
  // Wallpaper n of a PC box: behind the box (kWallW x kWallH), or the game's own
  // picture with its header (at most kWallpaperW x kWallpaperH). False if there is none.
  static constexpr int kWallW = 252, kWallH = 162, kWallpaperW = 162, kWallpaperH = 148;
  virtual bool wallpaper(int n, bool whole, float x, float y, float depth) {
    (void)n, (void)whole, (void)x, (void)y, (void)depth;
    return false;
  }
  virtual bool still_part(uint32_t name, float x, float y, int sx, int sy, int sw, int sh, float depth) {
    (void)name, (void)x, (void)y, (void)sx, (void)sy, (void)sw, (void)sh, (void)depth;
    return false;
  }

  // The player as dressed (wear.pak): from the front, 80x80 at a whole-number
  // scale, and a frame of the walking sheet with its feet's middle at (x, y).
  // False if the packs lack the pictures.
  virtual bool player_front(const world::Look&, float x, float y, int scale, float depth) {
    (void)x, (void)y, (void)scale, (void)depth;
    return false;
  }
  virtual bool player_walk(const world::Look&, int pattern, int dir, float x, float y, float depth) {
    (void)pattern, (void)dir, (void)x, (void)y, (void)depth;
    return false;
  }

  // Part of a Game Corner image at 1x. The app loads them while a game is open.
  virtual void art(Art, float x, float y, int sx, int sy, int sw, int sh, bool mirror, float depth) {
    (void)x, (void)y, (void)sx, (void)sy, (void)sw, (void)sh, (void)mirror, (void)depth;
  }

  // Pixel-art pieces built by ui::px (D-062), kept by the painter under a key
  // so each one is built once, not every frame. A painter that does not draw
  // (host tests) reports every key as present so nothing is built.
  virtual bool has_pixmap(uint64_t key) {
    (void)key;
    return true;
  }
  virtual void put_pixmap(uint64_t key, const px::Image& img) { (void)key, (void)img; }
  virtual void drop_pixmaps() {}  // forgets them all
  virtual void pixmap(uint64_t key, float x, float y, float depth = 0.5f) { (void)key, (void)x, (void)y, (void)depth; }

  // Text with the DS drop shadow: the shadow colour right, below and diagonally.
  void text_ds(float x, float y, const char* s, float scale, uint32_t rgba, uint32_t shadow, Align a = Align::Left,
               float depth = 0.5f) {
    if (shadow & 0xFF) {  // a clear one is none
      text(x + 1, y, s, scale, shadow, a, depth);
      text(x, y + 1, s, scale, shadow, a, depth);
      text(x + 1, y + 1, s, scale, shadow, a, depth);
    }
    text(x, y, s, scale, rgba, a, depth + 0.001f);
  }

  void outline(float x, float y, float w, float h, float t, uint32_t rgba, float depth = 0.6f) {
    rect(x, y, w, t, rgba, depth);
    rect(x, y + h - t, w, t, rgba, depth);
    rect(x, y + t, t, h - 2 * t, rgba, depth);
    rect(x + w - t, y + t, t, h - 2 * t, rgba, depth);
  }
};

}  // namespace pif::ui
