#pragma once
#include "ui/painter.h"

namespace pif::ui {

// Word-wraps s into at most max_lines lines of `stride` bytes each in buf,
// measured with the painter at `scale` against `width`. '\n' breaks a line.
// Returns the line count. Measuring costs a glyph layout per call on the
// 3DS, so callers wrap once per text and keep the lines.
int wrap_text(Painter& p, const char* s, float scale, float width, char* buf, int stride, int max_lines);

}  // namespace pif::ui
