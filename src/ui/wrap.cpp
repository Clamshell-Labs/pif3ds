#include "ui/wrap.h"

namespace pif::ui {

int wrap_text(Painter& p, const char* s, float scale, float width, char* buf, int stride, int max_lines) {
  int lines = 0;
  while (s && *s && lines < max_lines) {
    char* line = buf + lines * stride;
    int n = 0, last_space = -1;
    line[0] = 0;
    while (s[n] && s[n] != '\n' && n < stride - 1) {
      line[n] = s[n];
      line[n + 1] = 0;
      if (s[n] == ' ') last_space = n;
      if (p.text_width(line, scale) > width && last_space > 0) {
        n = last_space;
        break;
      }
      ++n;
    }
    // Out of buffer mid-word: break at the last space instead.
    if (n == stride - 1 && s[n] && s[n] != ' ' && s[n] != '\n' && last_space > 0) n = last_space;
    line[n] = 0;
    ++lines;
    s += n;
    while (*s == ' ' || *s == '\n') ++s;
  }
  return lines;
}

}  // namespace pif::ui
