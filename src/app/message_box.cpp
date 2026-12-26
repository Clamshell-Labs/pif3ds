#include "app/message_box.h"

#include <cstdio>
#include <cstring>

#include "ui/theme.h"
#include "ui/ui.h"

namespace pif::app {

namespace {
constexpr float kScale = 0.6f;
constexpr float kBoxX = 6, kBoxY = 170, kBoxW = 388, kBoxH = 64;
constexpr float kTextX = kBoxX + 12, kLineH = 20;
constexpr float kTextW = kBoxW - 24;
constexpr int kLinesPerPage = 2;
constexpr u32 kBoxBg = C2D_Color32(0xF8, 0xF8, 0xF8, 0xF0);
constexpr u32 kBoxEdge = C2D_Color32(0x50, 0x60, 0x80, 0xFF);
constexpr u32 kCursor = C2D_Color32(0xE0, 0x40, 0x40, 0xFF);

// \c[n] colours of the default windowskin (dark text on a light box).
u32 text_color(char code) {
  switch (code) {
    case '1': return C2D_Color32(0x20, 0x60, 0xD0, 0xFF);
    case '2': case 'r': return C2D_Color32(0xD0, 0x30, 0x30, 0xFF);
    case '3': return C2D_Color32(0x30, 0x90, 0x30, 0xFF);
    case '4': return C2D_Color32(0x20, 0x90, 0xA0, 0xFF);
    case '5': return C2D_Color32(0xA0, 0x40, 0xA0, 0xFF);
    case '6': return C2D_Color32(0xB0, 0x90, 0x10, 0xFF);
    case '7': return C2D_Color32(0x80, 0x80, 0x80, 0xFF);
    case '8': return C2D_Color32(0xF8, 0xF8, 0xF8, 0xFF);
    case 'b': return C2D_Color32(0x30, 0x50, 0xD0, 0xFF);
    default: return C2D_Color32(0x40, 0x40, 0x48, 0xFF);
  }
}

// Copies bytes without colour codes.
int strip(const char* s, int n, char* out, int cap) {
  int k = 0;
  for (int i = 0; i < n && k + 1 < cap; ++i) {
    if (s[i] == world::kTextColor) {
      ++i;
      continue;
    }
    out[k++] = s[i];
  }
  out[k] = 0;
  return k;
}

C2D_TextBuf g_measure = nullptr;

// Fusion Lab box: a card along the bottom of the top screen, 2 lines of the 13 px font.
constexpr int kPxX = 4, kPxY = 184, kPxW = 392, kPxH = 52, kPxLineH = 16;

// C2D colours are ABGR; the painter takes RGBA.
uint32_t to_rgba(u32 c) {
  return ((c & 0xFF) << 24) | (((c >> 8) & 0xFF) << 16) | (((c >> 16) & 0xFF) << 8) | (c >> 24);
}

// The windowskin's colours for a dark box: plain text turns white, the others lighter.
uint32_t lit(uint32_t rgba) {
  const uint32_t r = rgba >> 24, g = rgba >> 16 & 0xFF, b = rgba >> 8 & 0xFF;
  if (r < 0x50 && g < 0x50 && b < 0x50) return 0xF8F8F8FFu;
  const auto up = [](uint32_t v) { return v + (0xFF - v) * 9 / 20; };
  return up(r) << 24 | up(g) << 16 | up(b) << 8 | 0xFF;
}

float measure(const char* s, int n, void* user) {
  char tmp[world::MessageState::kTextLen];
  strip(s, n, tmp, sizeof tmp);
  if (user) return static_cast<ui::Painter*>(user)->text_width(tmp, kScale);
  C2D_TextBufClear(g_measure);
  C2D_Text t;
  C2D_TextParse(&t, g_measure, tmp);
  float w = 0, h = 0;
  C2D_TextGetDimensions(&t, kScale, kScale, &w, &h);
  return w;
}
}  // namespace

void MessageBox::init() {
  measure_buf_ = C2D_TextBufNew(1024);
  draw_buf_ = C2D_TextBufNew(1024);
}

void MessageBox::shutdown() {
  if (measure_buf_) C2D_TextBufDelete(measure_buf_);
  if (draw_buf_) C2D_TextBufDelete(draw_buf_);
  measure_buf_ = draw_buf_ = nullptr;
}

void MessageBox::layout(const world::MessageState& m) {
  if (std::strcmp(text_, m.text) == 0 && active_) return;  // choices added to the same text
  const size_t n = strnlen(m.text, sizeof text_ - 1);
  std::memcpy(text_, m.text, n);
  text_[n] = 0;
  g_measure = measure_buf_;
  line_count_ = pixel() ? world::wrap_text(text_, kPxW - 20, measure, painter_, lines_, kMaxLines)
                        : world::wrap_text(text_, kTextW, measure, nullptr, lines_, kMaxLines);
  page_ = 0;
  shown_ = 0;
}

bool MessageBox::update(world::World& w, uint32_t down, uint32_t held) {
  keys_used_ = false;
  const world::MessageState& m = w.message();
  if (swallow_) {
    if (!(held & (KEY_A | KEY_B))) swallow_ = false;
    if (!m.active) return true;
  }
  if (!m.active) {
    active_ = false;
    return false;
  }
  if (m.serial != serial_ || !active_) {
    layout(m);
    serial_ = m.serial;
    active_ = true;
  }
  // Bytes on the current page.
  page_bytes_ = 0;
  for (int i = page_; i < page_ + kLinesPerPage && i < line_count_; ++i) page_bytes_ += lines_[i].len;
  if (shown_ < page_bytes_) shown_ += reveal_;
  const bool last_page = page_ + kLinesPerPage >= line_count_;
  if (last_page && shown_ >= page_bytes_ && m.choice_count > 0) return true;  // the bottom screen picks
  if (down & (KEY_A | KEY_B)) {
    keys_used_ = true;
    advance(w);
  }
  return true;
}

screens::Prompt MessageBox::prompt(const world::World& w) const {
  screens::Prompt p;
  const world::MessageState& m = w.message();
  if (!m.active || !active_) return p;
  p.serial = serial_;
  const bool page_done = shown_ >= page_bytes_;
  const bool last_page = page_ + kLinesPerPage >= line_count_;
  if (!page_done) {
    p.mode = screens::Prompt::Mode::Reading;
  } else if (last_page && m.choice_count > 0) {
    p.mode = screens::Prompt::Mode::Choices;
    p.count = m.choice_count < screens::Prompt::kMaxChoices ? m.choice_count : screens::Prompt::kMaxChoices;
    for (int i = 0; i < p.count; ++i) p.choices[i] = m.choices[i];
    p.cancel_value = m.cancel_value;
  } else if (last_page && m.keep_open) {
    p.mode = screens::Prompt::Mode::Reading;  // choices are on their way
  } else {
    p.mode = screens::Prompt::Mode::Continue;
  }
  return p;
}

void MessageBox::advance(world::World& w) {
  const world::MessageState& m = w.message();
  if (!m.active || !active_) return;
  const bool last_page = page_ + kLinesPerPage >= line_count_;
  if (shown_ < page_bytes_) {
    shown_ = page_bytes_;
  } else if (!last_page) {
    page_ += kLinesPerPage;
    shown_ = 0;
  } else if (m.choice_count == 0 && !m.keep_open) {
    swallow_ = true;
    active_ = false;
    w.close_message(-1);
  }
}

void MessageBox::choose(world::World& w, int value) {
  const world::MessageState& m = w.message();
  if (!m.active || !active_ || m.choice_count == 0) return;
  swallow_ = true;
  active_ = false;
  w.close_message(value);
}

bool MessageBox::pixel() const { return painter_ && ui::theme().pixel; }

void MessageBox::draw_line(const char* s, int n, float x, float y, uint32_t color) {
  // Segments between colour codes, drawn one after another.
  char seg[world::MessageState::kTextLen];
  int i = 0;
  while (i < n) {
    if (s[i] == world::kTextColor && i + 1 < n) {
      color = text_color(s[i + 1]);
      i += 2;
      continue;
    }
    int j = i;
    while (j < n && s[j] != world::kTextColor) ++j;
    const int k = j - i < static_cast<int>(sizeof seg) - 1 ? j - i : static_cast<int>(sizeof seg) - 1;
    std::memcpy(seg, s + i, static_cast<size_t>(k));
    seg[k] = 0;
    if (pixel()) {
      painter_->text_ds(x, y, seg, kScale, ink_.on_dark ? lit(to_rgba(color)) : color == text_color('0') ? ink_.text : to_rgba(color), ink_.shadow,
                         ui::Align::Left, 0.9f);
      x += painter_->text_width(seg, kScale);
      i = j;
      continue;
    }
    C2D_Text t;
    C2D_TextParse(&t, draw_buf_, seg);
    C2D_TextOptimize(&t);
    C2D_DrawText(&t, C2D_WithColor, x, y, 0.9f, kScale, kScale, color);
    float tw = 0, th = 0;
    C2D_TextGetDimensions(&t, kScale, kScale, &tw, &th);
    x += tw;
    i = j;
  }
}

void MessageBox::draw(const world::World& w) {
  const world::MessageState& m = w.message();
  if (!m.active || !active_) return;
  C2D_TextBufClear(draw_buf_);
  const bool px = pixel();
  if (px) {
    ink_ = ui::draw_message(*painter_, {kPxX, kPxY, kPxW, kPxH}, false, 0.85f);
  } else {
    C2D_DrawRectSolid(kBoxX - 2, kBoxY - 2, 0.85f, kBoxW + 4, kBoxH + 4, kBoxEdge);
    C2D_DrawRectSolid(kBoxX, kBoxY, 0.86f, kBoxW, kBoxH, kBoxBg);
  }
  if (m.purse != world::MessageState::Purse::None) {  // \\G, \\CN: the player's money or coins, top right
    char line[32];
    const bool coins = m.purse == world::MessageState::Purse::Coins;
    std::snprintf(line, sizeof line, coins ? "%d Coins" : "$%d", static_cast<int>(coins ? w.state().coins : w.state().money));
    if (px) {
      ui::draw_card(*painter_, {288, 4, 108, 26}, false, ui::theme().panel, 0.85f);
      painter_->text_ds(388, 10, line, kScale, ui::theme().strong, ui::theme().shadow, ui::Align::Right, 0.9f);
    } else {
      C2D_DrawRectSolid(288, 4, 0.85f, 108, 26, kBoxBg);
      draw_line(line, static_cast<int>(std::strlen(line)), 296, 8, text_color('0'));
    }
  }
  int budget = shown_;
  uint32_t color = text_color('0');
  for (int i = 0; i < kLinesPerPage && page_ + i < line_count_ && budget > 0; ++i) {
    const world::TextLine& l = lines_[page_ + i];
    int n = l.len < budget ? l.len : budget;
    // Never cut a UTF-8 character or a colour code in half.
    int k = 0;
    while (k < n) {
      const char* c = text_ + l.start + k;
      const int step = *c == world::kTextColor ? 2 : world::utf8_len(c);
      if (k + step > n) break;
      k += step;
    }
    if (px) draw_line(text_ + l.start, k, kPxX + 10, kPxY + 9 + i * kPxLineH, color);
    else draw_line(text_ + l.start, k, kTextX, kBoxY + 10 + i * kLineH, color);
    // The colour carries over to the next line.
    for (int j = 0; j + 1 < l.len; ++j)
      if (text_[l.start + j] == world::kTextColor) color = text_color(text_[l.start + j + 1]);
    budget -= l.len;
  }
  const bool page_done = shown_ >= page_bytes_;
  const bool last_page = page_ + kLinesPerPage >= line_count_;
  const bool blink = page_done && (!last_page || m.choice_count == 0) && (w.frame() / 20) % 2 == 0;
  if (blink && px)
    painter_->text_ds(kPxX + kPxW - 16, kPxY + kPxH - 18, "\xE2\x96\xBC", kScale, 0xE04848FFu, ink_.shadow,
                      ui::Align::Left, 0.9f);
  else if (blink)
    C2D_DrawRectSolid(kBoxX + kBoxW - 16, kBoxY + kBoxH - 12, 0.9f, 8, 6, kCursor);
}

}  // namespace pif::app
