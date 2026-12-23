#pragma once
#include <cstdint>
#include <memory>

namespace pif {

struct Picture {
  int w = 0, h = 0;
  std::unique_ptr<uint8_t, void (*)(void*)> rgba{nullptr, nullptr};  // r, g, b, a, by rows
};

// Half the size, keeping every other pixel: for art drawn in blocks of 2x2
// whose first row and column are half a block.
void keep_every_other(Picture* pic);
// A PNG or JPEG file's pixels. halve: at half the size, each pixel the average of four.
bool decode_picture(const uint8_t* file, uint32_t size, bool halve, Picture* out);
// Turns every colour by this many degrees around the colour wheel (Bitmap#hue_change).
void turn_hue(Picture* p, int degrees);
bool picture_size(const uint8_t* file, uint32_t size, int* w, int* h);

}  // namespace pif
