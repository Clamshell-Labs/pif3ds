#include "app/tint_layer.h"

#include <algorithm>

namespace pif::app {

bool TintLayer::ready() {
  if (target_) return true;
  if (failed_) return false;
  failed_ = true;  // unless all of it works; the map then stays untinted
  if (!C3D_TexInitVRAM(&tex_, kW, kH, GPU_RGBA8)) return false;
  C3D_TexSetFilter(&tex_, GPU_NEAREST, GPU_NEAREST);
  target_ = C3D_RenderTargetCreateFromTex(&tex_, GPU_TEXFACE_2D, 0, GPU_RB_DEPTH16);
  if (!target_) {
    C3D_TexDelete(&tex_);
    return false;
  }
  failed_ = false;
  return true;
}

void TintLayer::shutdown() {
  if (!target_) return;
  C3D_RenderTargetDelete(target_);
  C3D_TexDelete(&tex_);
  target_ = nullptr;
}

void TintLayer::begin(C3D_RenderTarget* screen, const world::DayTone& tone) {
  on_ = !tone.none() && ready();
  tone_ = tone;
  if (on_) C2D_TargetClear(target_, C2D_Color32(0, 0, 0, 0xFF));
  C2D_SceneBegin(on_ ? target_ : screen);
}

void TintLayer::end(C3D_RenderTarget* screen) {
  if (!on_) return;
  on_ = false;
  C2D_SceneBegin(screen);
  static const Tex3DS_SubTexture kSub = {400, 240, 0.0f, 1.0f, 400.0f / kW, 1.0f - 240.0f / kH};
  // C2D sets up its own colour stages as it takes the image; ours replace them
  // before the flush that draws it.
  C2D_DrawImageAt(C2D_Image{&tex_, &kSub}, 0, 0, 0.5f, nullptr, 1.0f, 1.0f);
  auto byte = [](float v) { return static_cast<u8>(std::clamp(v, 0.0f, 255.0f) + 0.5f); };
  auto stage = [](int i, GPU_COMBINEFUNC f, GPU_TEVSRC a, GPU_TEVSRC b, GPU_TEVSRC c, u32 constant) {
    C3D_TexEnv* e = C3D_GetTexEnv(i);
    C3D_TexEnvInit(e);
    C3D_TexEnvSrc(e, C3D_RGB, a, b, c);
    C3D_TexEnvFunc(e, C3D_RGB, f);
    C3D_TexEnvSrc(e, C3D_Alpha, GPU_CONSTANT, GPU_CONSTANT, GPU_CONSTANT);
    C3D_TexEnvFunc(e, C3D_Alpha, GPU_REPLACE);
    C3D_TexEnvColor(e, constant);
    return e;
  };
  auto same = [](u8 v) { return C2D_Color32(v, v, v, 0xFF); };
  // 0-2: the brightness, 0.299 r + 0.587 g + 0.114 b.
  C3D_TexEnvOpRgb(stage(0, GPU_MODULATE, GPU_TEXTURE0, GPU_CONSTANT, GPU_CONSTANT, same(76)), GPU_TEVOP_RGB_SRC_R);
  C3D_TexEnvOpRgb(stage(1, GPU_MULTIPLY_ADD, GPU_TEXTURE0, GPU_CONSTANT, GPU_PREVIOUS, same(150)), GPU_TEVOP_RGB_SRC_G);
  C3D_TexEnvOpRgb(stage(2, GPU_MULTIPLY_ADD, GPU_TEXTURE0, GPU_CONSTANT, GPU_PREVIOUS, same(29)), GPU_TEVOP_RGB_SRC_B);
  // 3: grey by that much. 4 and 5: add and take away the colour.
  stage(3, GPU_INTERPOLATE, GPU_PREVIOUS, GPU_TEXTURE0, GPU_CONSTANT, same(byte(tone_.gray)));
  stage(4, GPU_ADD, GPU_PREVIOUS, GPU_CONSTANT, GPU_CONSTANT, C2D_Color32(byte(tone_.r), byte(tone_.g), byte(tone_.b), 0xFF));
  stage(5, GPU_SUBTRACT, GPU_PREVIOUS, GPU_CONSTANT, GPU_CONSTANT, C2D_Color32(byte(-tone_.r), byte(-tone_.g), byte(-tone_.b), 0xFF));
  C2D_Flush();
  C2D_Prepare();  // C2D's own stages again
}

}  // namespace pif::app
