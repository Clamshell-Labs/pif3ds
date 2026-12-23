#include "gfx/sprites.h"

#include "core/swizzle.h"

namespace pif::gfx {

bool CharTexture::load(const world::CharAtlas& atlas) { return begin(atlas) && upload(1 << 30); }

bool CharTexture::upload(int max_rows) {
  if (!loaded_ || uploaded_rows_ >= tex_h_) return true;
  const int end = uploaded_rows_ + max_rows < tex_h_ ? uploaded_rows_ + max_rows : tex_h_;
  swizzle_rgba8_rows(static_cast<uint32_t*>(tex_.data), tex_.width, atlas_->rgba(), atlas_->atlas_w(),
                     atlas_->atlas_h(), static_cast<uint32_t>(uploaded_rows_), static_cast<uint32_t>(end));
  uploaded_rows_ = end;
  if (uploaded_rows_ < tex_h_) return false;
  C3D_TexFlush(&tex_);
  return true;
}

bool CharTexture::begin(const world::CharAtlas& atlas) {
  unload();
  if (atlas.empty()) return true;
  const uint32_t w = texture_dim(atlas.atlas_w()), h = texture_dim(atlas.atlas_h());
  if (!C3D_TexInit(&tex_, static_cast<u16>(w), static_cast<u16>(h), GPU_RGBA8)) return false;
  tex_h_ = static_cast<int>(h);
  uploaded_rows_ = 0;
  C3D_TexSetFilter(&tex_, GPU_NEAREST, GPU_NEAREST);
  C3D_TexSetWrap(&tex_, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
  atlas_ = &atlas;
  loaded_ = true;
  return true;
}

void CharTexture::unload() {
  if (loaded_) C3D_TexDelete(&tex_);
  loaded_ = false;
  atlas_ = nullptr;
}

int CharTexture::frame_h(int sheet) const {
  if (!loaded_ || !ready() || sheet < 0 || sheet >= atlas_->sheet_count()) return 0;
  return atlas_->sheet(sheet).frame_h;
}

namespace {
void draw_part(C3D_Tex* tex, const world::SheetInfo& s, int col, int row, int y0, int y1, float x, float y, uint8_t alpha,
               float depth) {
  if (y1 <= y0) return;
  const float tw = tex->width, th = tex->height;
  const float u0 = static_cast<float>(s.x + col * s.frame_w);
  const float v0 = static_cast<float>(s.y + row * s.frame_h + y0);
  Tex3DS_SubTexture sub;
  sub.width = s.frame_w;
  sub.height = static_cast<u16>(y1 - y0);
  sub.left = u0 / tw;
  sub.right = (u0 + s.frame_w) / tw;
  sub.top = 1.0f - v0 / th;
  sub.bottom = 1.0f - (v0 + static_cast<float>(y1 - y0)) / th;
  C2D_Image img{tex, &sub};
  if (alpha == 255) {
    C2D_DrawImageAt(img, x, y + static_cast<float>(y0), depth);
  } else {
    C2D_ImageTint tint;
    C2D_AlphaImageTint(&tint, alpha / 255.0f);
    C2D_DrawImageAt(img, x, y + static_cast<float>(y0), depth, &tint);
  }
}
}  // namespace

void CharTexture::draw(int sheet, int pattern, int dir, float foot_x, float foot_y, int bush_px,
                       uint8_t opacity, int clip_top_px) const {
  if (!loaded_ || !ready() || sheet < 0 || sheet >= atlas_->sheet_count()) return;
  draw_frame(&tex_, atlas_->sheet(sheet), pattern, dir, foot_x, foot_y, bush_px, opacity, clip_top_px);
}

void draw_frame(C3D_Tex* tex, const world::SheetInfo& s, int pattern, int dir, float foot_x, float foot_y, int bush_px,
                uint8_t opacity, int clip_top_px, float depth) {
  const int col = pattern & 3, row = world::sheet_row(dir);
  const float x = foot_x - static_cast<float>(s.frame_w / 2);
  const float y = foot_y - static_cast<float>(s.frame_h);
  const int h = s.frame_h;
  const int top = clip_top_px < 0 ? 0 : (clip_top_px > h ? h : clip_top_px);
  if (bush_px <= 0) {
    if (top < h) draw_part(tex, s, col, row, top, h, x, y, opacity, depth);
    return;
  }
  // BushBitmap: opaque above the bush line, one row at 2/3, the rest at 1/3.
  const int cy = h - bush_px;
  if (top < cy) draw_part(tex, s, col, row, top, cy, x, y, opacity, depth);
  if (top <= cy) draw_part(tex, s, col, row, cy, cy + 1, x, y, static_cast<uint8_t>(opacity * 170 / 255), depth);
  draw_part(tex, s, col, row, cy + 1 > top ? cy + 1 : top, h, x, y, static_cast<uint8_t>(opacity * 85 / 255), depth);
}

}  // namespace pif::gfx
