#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// The pixel-art kit behind the Fusion Lab style (D-062). Every UI piece is
// built here, on the CPU, at 1x, by the same rules as the design tools that
// produced the approved mockups (tools/skin): hand-tuned corner profiles, 1px
// outlines grown from one mask, hue-shifted shading ramps, dither seams and
// the hand-corrected selection ring. Nothing is ever scaled, so every art
// pixel is one screen pixel. Colours are 0xRRGGBBAA; 0 is transparent.
namespace pif::ui::px {

struct Image {
  int w = 0, h = 0;
  std::vector<uint32_t> px;
  Image() = default;
  Image(int w_, int h_) : w(w_), h(h_), px(static_cast<size_t>(w_ > 0 && h_ > 0 ? w_ * h_ : 0), 0u) {}
  uint32_t& at(int x, int y) { return px[static_cast<size_t>(y * w + x)]; }
  uint32_t at(int x, int y) const { return px[static_cast<size_t>(y * w + x)]; }
  bool in(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h; }
  // Alpha-over `src` at (x, y); the kit only uses opaque or clear pixels.
  void over(const Image& src, int x, int y);
};

struct Mask {
  int w = 0, h = 0;
  std::vector<uint8_t> m;
  Mask() = default;
  Mask(int w_, int h_, bool v = false) : w(w_), h(h_), m(static_cast<size_t>(w_ * h_), v ? 1 : 0) {}
  bool get(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h && m[static_cast<size_t>(y * w + x)]; }
  void set(int x, int y, bool v) {
    if (x >= 0 && y >= 0 && x < w && y < h) m[static_cast<size_t>(y * w + x)] = v ? 1 : 0;
  }
};

// Hue-shifted ramp: k < 1 darkens towards blue, k > 1 lightens towards yellow.
uint32_t shade(uint32_t rgba, double k);

// Corner profile of the rounded shapes (the r10 curve and its family):
// row i of a corner is inset by profile(r)[i] pixels.
const std::vector<int>& profile(int r);
Mask rmask(int w, int h, int r);
Mask edge4(const Mask& m);  // a thin (8-connected) outline: pixels with a 4-neighbour outside
Mask dilate(const Mask& m, int conn);

// Fusion Lab capsule button, w x h, with 3px of room on every side for the
// selection ring: the result is (w + 6) x (h + 6), drawn at (x - 3, y - 3).
// Reproduces the hand-corrected "back" base pixel for pixel at 301 x 47.
constexpr int kRingPad = 3;
Image capsule(int w, int h, uint32_t base, bool selected, bool round_ends = true);
// The corner radius a capsule of this size uses.
int capsule_radius(int h, bool round_ends);

struct CardStyle {
  uint32_t fill = 0xF8F8F8FF, outline = 0x0E5A60FF, inner = 0xFFFFFFFF, lip = 0xC8DCDCFF;
  int r = 8;
};
// White rounded info panel: one outline, a 1px top bevel and a 2px bottom lip.
Image card(int w, int h, const CardStyle& s);
// The same panel with the selection ring around it, (w + 6) x (h + 6).
Image card_selected(int w, int h, const CardStyle& s);

// 10 x 10 party ball: 0 ok, 1 fainted, 2 empty slot.
Image party_ball(int state, uint32_t edge, uint32_t empty);
// 14 x 14 red and white ball, for packs without the game's thrown balls.
Image plain_ball();
// 11 x 11 gold star of a shiny Pokémon.
Image star();

// The bottom screen's teal ground with the DNA weave tile; (ox, oy) is
// where the image sits on the screen, so pieces of ground line up.
// Battler base: a filled ellipse with a 1 px darker rim and a lighter top band.
Image oval(int w, int h, uint32_t fill);
// Pale dotted sheet for top-screen menus (Fusion Lab keyboard/summary mocks).
Image lattice(int w, int h);
Image dna_ground(int w, int h, int ox = 0, int oy = 0);

}  // namespace pif::ui::px
