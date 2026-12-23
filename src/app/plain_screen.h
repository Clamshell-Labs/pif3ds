#pragma once
// A plain two-screen text UI for the app's own screens that run outside the
// game (setup/conversion, updates): no packs or fonts needed.
#include <3ds.h>
#include <citro2d.h>

#include <string>

namespace pif::app {

inline constexpr u32 kBg = C2D_Color32(0x18, 0x1C, 0x2A, 0xFF);
inline constexpr u32 kBg2 = C2D_Color32(0x10, 0x12, 0x1A, 0xFF);
inline constexpr u32 kText = C2D_Color32(0xF0, 0xF0, 0xF0, 0xFF);
inline constexpr u32 kDim = C2D_Color32(0xA0, 0xA8, 0xB8, 0xFF);
inline constexpr u32 kAccent = C2D_Color32(0xFF, 0xC8, 0x40, 0xFF);
inline constexpr u32 kBar = C2D_Color32(0x3C, 0xC8, 0x8C, 0xFF);
inline constexpr u32 kBad = C2D_Color32(0xFF, 0x70, 0x70, 0xFF);


class PlainScreen {
 public:
  PlainScreen(C3D_RenderTarget* top, C3D_RenderTarget* bottom) : top_(top), bottom_(bottom), buf_(C2D_TextBufNew(4096)) {}
  ~PlainScreen() { C2D_TextBufDelete(buf_); }

  void begin() {
    C2D_TextBufClear(buf_);
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    C2D_TargetClear(top_, kBg);
    C2D_TargetClear(bottom_, kBg2);
    C2D_SceneBegin(top_);
  }
  void bottom() { C2D_SceneBegin(bottom_); }
  void end() { C3D_FrameEnd(0); }

  // Wrapped at `width` px; returns the y below the text.
  float text(const std::string& s, float x, float y, float size, u32 color, float width = 380.0f) {
    C2D_Text t;
    C2D_TextParse(&t, buf_, s.c_str());
    C2D_TextOptimize(&t);
    C2D_DrawText(&t, C2D_WithColor | C2D_WordWrap, x, y, 0.0f, size, size, color, width);
    float w = 0, h = 0;
    C2D_TextGetDimensions(&t, size, size, &w, &h);
    // Word-wrapped height isn't reported; estimate from the unwrapped width.
    const int lines = 1 + static_cast<int>(w / width);
    return y + h * static_cast<float>(lines) + 4.0f;
  }
  void bar(float x, float y, float w, float h, float frac) {
    C2D_DrawRectSolid(x, y, 0.0f, w, h, C2D_Color32(0x30, 0x34, 0x44, 0xFF));
    C2D_DrawRectSolid(x, y, 0.0f, w * (frac < 0 ? 0 : frac > 1 ? 1 : frac), h, kBar);
  }

 private:
  C3D_RenderTarget* top_;
  C3D_RenderTarget* bottom_;
  C2D_TextBuf buf_;
};

}  // namespace pif::app
