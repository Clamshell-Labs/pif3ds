#pragma once
#include <vector>

#include "ui/pixel.h"

// The drawing steps every style's pieces share (pixel.cpp). Only for the
// ui::px sources; screens use ui.h.
namespace pif::ui::px::kit {

constexpr int kRingK = 17;  // the corner of a hand-drawn selection ring, padding included

const std::vector<int>& tk_corner(int r);
Mask tk_shape(int w, int h, int r);
// A filled rounded box, its corners given inclusive.
void rr_fill(Image& img, int x0, int y0, int x1, int y1, int r, uint32_t c);
// The selection ring grown from the piece's own outline.
Image ring_generic(const Image& a, uint32_t fill, uint32_t edge);
// A hand-drawn r10 ring, stretched by its straight runs.
Image ring_from_template(const Image& a, const uint32_t* corners, const uint32_t* runs);
void finish_glossy(Image& a, int w, int h, int r, uint32_t outline, uint32_t base, uint32_t gloss);

}  // namespace pif::ui::px::kit
