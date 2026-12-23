#pragma once
#include <cstddef>
#include <cstdint>

#include "world/game_state.h"

namespace pif::world {

// Control byte in expanded message text: kTextColor followed by '0'..'9'
// (\c[n]), 'r' or 'b' (\r, \b: the female / male text colours).
constexpr char kTextColor = '\x01';

// Expands message escapes (pbMessage's \PN, \v[n], \c[n], \n, ...) into
// display text. Codes we do not display (waits, sound, windows) are dropped.
// PC keys the game's text names become this port's controls (kControlText).
// Always NUL-terminates; truncates at cap.
void expand_message(const char* src, char* out, size_t cap, const GameState& gs);

// Word wrapping for the message box. measure returns the width of bytes
// [s, s + n) as drawn (it must skip kTextColor codes). Breaks at spaces and
// '\n'; a word wider than the box is split between characters. Returns the
// number of lines written (at most max_lines).
struct TextLine {
  uint16_t start, len;
};
using MeasureFn = float (*)(const char* s, int n, void* ctx);
int wrap_text(const char* text, float max_w, MeasureFn measure, void* ctx, TextLine* out, int max_lines);

// Length of the UTF-8 character starting at s (1 for invalid bytes).
int utf8_len(const char* s);

}  // namespace pif::world
