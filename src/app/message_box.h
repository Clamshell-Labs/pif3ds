#pragma once
#include <3ds.h>
#include <citro2d.h>

#include <cstdint>

#include "screens/choice.h"
#include "ui/painter.h"
#include "ui/ui.h"
#include "world/text.h"
#include "world/world.h"

namespace pif::app {

// The pbMessage window on the top screen: two lines at a time, text revealed
// a few characters per frame, A (or a tap on the bottom screen) to advance.
// Choices are buttons on the bottom screen (screens::ChoicePanel); this
// class reports the prompt and applies what the panel returns.
class MessageBox {
 public:
  static constexpr int kMaxLines = 32;

  void init();
  void shutdown();
  // Handles input while a message is shown. Returns true when it used the
  // input (the player must not act on it this frame).
  bool update(world::World& w, uint32_t down, uint32_t held);
  void draw(const world::World& w);

  // What the bottom screen should offer right now.
  screens::Prompt prompt(const world::World& w) const;
  // A tap: same as A outside choices.
  void advance(world::World& w);
  void choose(world::World& w, int value);
  // True when update() acted on A or B this frame (the bottom screen must
  // not act on the same press).
  bool keys_used() const { return keys_used_; }
  void set_reveal_per_frame(int n) { reveal_ = n > 0 ? n : 1; }
  // Pixel styles (Fusion Lab) draw the box as a card with the pixel font.
  void set_painter(ui::Painter* p) { painter_ = p; }

 private:
  void layout(const world::MessageState& m);
  void draw_line(const char* s, int n, float x, float y, uint32_t color);
  bool pixel() const;

  ui::Painter* painter_ = nullptr;
  ui::Ink ink_{};  // of the box as drawn this frame

  C2D_TextBuf measure_buf_ = nullptr;
  C2D_TextBuf draw_buf_ = nullptr;
  char text_[world::MessageState::kTextLen] = "";
  world::TextLine lines_[kMaxLines] = {};
  int line_count_ = 0;
  int page_ = 0;       // first line on screen
  int shown_ = 0;      // bytes of the current page revealed
  int page_bytes_ = 0;
  bool keys_used_ = false;
  int reveal_ = 3;  // bytes per frame (Options > Text speed)
  uint32_t serial_ = 0;
  bool active_ = false;
  bool swallow_ = false;  // ignore A until it is released after closing
};

}  // namespace pif::app
