#include "world/text.h"

#include <cstdio>
#include <cstring>

namespace pif::world {

namespace {

bool starts(const char* p, const char* lit) { return std::strncmp(p, lit, std::strlen(lit)) == 0; }

// Skips "[...]" after a code, nested brackets included (\f[\v[4]]);
// returns the position after it.
const char* skip_bracket(const char* p) {
  if (*p != '[') return p;
  int depth = 0;
  for (; *p; ++p) {
    if (*p == '[') ++depth;
    else if (*p == ']' && --depth == 0) return p + 1;
  }
  return p;
}

struct Out {
  char* buf;
  size_t cap, n;
  void put(char c) {
    if (n + 1 < cap) buf[n++] = c;
  }
  void puts(const char* s) {
    while (*s) put(*s++);
  }
};

}  // namespace

namespace {
// End of a known formatting tag starting at p ('<'), or nullptr.
const char* format_tag_end(const char* p) {
  static const char* const kTags[] = {"b", "i", "u", "s", "ac", "al", "ar", "r", "br", "br/", "c2", "c3",
                                      "o", "fn", "fs", "outln", "outln2", "icon", "sup", "sub"};
  const char* q = p + 1;
  if (*q == '/') ++q;
  const char* name = q;
  while ((*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9') || *q == '/') ++q;
  const size_t len = static_cast<size_t>(q - name);
  bool known = false;
  for (const char* t : kTags) known = known || (std::strlen(t) == len && std::strncmp(t, name, len) == 0);
  if (!known) return nullptr;
  if (*q == '=')
    while (*q && *q != '>' && *q != '<') ++q;
  return *q == '>' ? q + 1 : nullptr;
}

// The game's text names PC keys. The same instruction with this port's
// controls (docs/HOW_TO_PLAY.md), as written in the event text, codes included.
// Done here and not in the converter, so packs converted earlier get it too.
// The Route 1 and Route 2 signs explain PC features the port lacks (F1 key
// bindings, speed-up key), so they give a tip that is true here instead. Other
// such lines (Ctrl in debug mode) stay as the game has them.
struct ControlText {
  const char *pc, *port;
};
constexpr ControlText kControlText[] = {
    {"Press 'Z' to run or set autorun in the options menu.",
     "Hold B to run, or set Default movement to Running in Options."},
    {"\\C[1]Run Button\\C[0]", "\\C[1]B Button\\C[0]"},
    {"You can change the game's control by pressing F1.",
     "Tap Pok\xC3\xA9mon, Bag or Save on the bottom screen, or press X to pick one with the D-pad."},
    {"You can press the speed-up key in and out of battles to make it go faster!",
     "You can set Text speed to Instant in Options!"},
};

const ControlText* control_text_at(const char* p) {
  for (const ControlText& t : kControlText)
    if (starts(p, t.pc)) return &t;
  return nullptr;
}
}  // namespace

void expand_message(const char* src, char* out, size_t cap, const GameState& gs) {
  if (cap == 0) return;
  Out o{out, cap, 0};
  const char* p = src ? src : "";
  // Codes that take a [...] argument and are not shown.
  static const char* const kDropWithArg[] = {"wtnp", "wt", "se", "me", "ff", "f", "ts", "l", "xn", "w", "ch"};
  // Codes without arguments that are not shown.
  static const char* const kDrop[] = {"CN", "wu", "wd", "op", "cl", "FT", "G", "^", "|", ".", "!"};
  const char* resume = nullptr;  // rest of src while p is in a kControlText line
  while (true) {
    if (!*p) {
      if (!resume) break;
      p = resume;
      resume = nullptr;
      continue;
    }
    if (!resume) {
      if (const ControlText* t = control_text_at(p)) {
        resume = p + std::strlen(t->pc);
        p = t->port;
        continue;
      }
    }
    if (*p == '<') {
      // Essentials formatting tags (getFormattedText): <b>, <i>, <u>, <ac>,
      // <c2=...>, <fs=...>… are dropped; <br> is a line break. Anything else
      // that looks like '<' text stays as it is.
      if (const char* q = format_tag_end(p)) {
        if (starts(p, "<br>") || starts(p, "<br/>")) o.put('\n');
        p = q;
        continue;
      }
    }
    if (p[0] == '\xC2' && p[1] == '\xA0') {  // no-break space: the font has none
      o.put(' ');
      p += p[2] == ' ' ? 3 : 2;
      continue;
    }
    if (*p != '\\') {
      o.put(*p++);
      continue;
    }
    const char* c = p + 1;
    if (starts(c, "PN") || starts(c, "pn")) {
      o.puts(gs.player_name);
      p = c + 2;
      continue;
    }
    if ((c[0] == 'v' || c[0] == 'V') && c[1] == '[') {
      int id = 0;
      const char* q = c + 2;
      while (*q >= '0' && *q <= '9') id = id * 10 + (*q++ - '0');
      if (const char* s = gs.variable_str(id)) {
        o.puts(s);
      } else {
        char num[16];
        std::snprintf(num, sizeof num, "%ld", static_cast<long>(gs.variable(id)));
        o.puts(num);
      }
      p = skip_bracket(c + 1);
      continue;
    }
    if ((c[0] == 'c' || c[0] == 'C') && c[1] == '[') {
      const int n = (c[2] >= '0' && c[2] <= '9') ? c[2] - '0' : 0;
      o.put(kTextColor);
      o.put(static_cast<char>('0' + n));
      p = skip_bracket(c + 1);
      continue;
    }
    bool dropped = false;
    for (const char* code : kDropWithArg) {
      const size_t n = std::strlen(code);
      if (std::strncmp(c, code, n) == 0 && c[n] == '[') {
        p = skip_bracket(c + n);
        dropped = true;
        break;
      }
    }
    if (dropped) continue;
    for (const char* code : kDrop) {
      const size_t n = std::strlen(code);
      if (std::strncmp(c, code, n) == 0) {
        p = c + n;
        dropped = true;
        break;
      }
    }
    if (dropped) continue;
    if (c[0] == 'g') {  // \g is \G: the money window, no text
      p = c + 1;
      continue;
    }
    switch (c[0]) {
      case 'n': o.put('\n'); p = c + 1; continue;
      case 'r': o.put(kTextColor); o.put('r'); p = c + 1; continue;
      case 'b': o.put(kTextColor); o.put('b'); p = c + 1; continue;
      case '\\': o.put('\\'); p = c + 1; continue;
      default: o.put('\\'); p = c; continue;  // unknown: keep it visible
    }
  }
  out[o.n] = 0;
}

int utf8_len(const char* s) {
  const auto c = static_cast<uint8_t>(*s);
  int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
  for (int i = 1; i < n; ++i)
    if ((static_cast<uint8_t>(s[i]) & 0xC0) != 0x80) return 1;
  return n;
}

int wrap_text(const char* text, float max_w, MeasureFn measure, void* ctx, TextLine* out, int max_lines) {
  int n = 0;
  const int total = static_cast<int>(std::strlen(text));
  int start = 0;
  while (start <= total && n < max_lines) {
    if (start == total) break;
    // Longest prefix that fits, preferring to end at a space.
    int end = start, last_space = -1;
    while (end < total && text[end] != '\n') {
      int step = text[end] == kTextColor && end + 1 < total ? 2 : utf8_len(text + end);
      if (measure(text + start, end + step - start, ctx) > max_w && end > start) break;
      if (text[end] == ' ') last_space = end;
      end += step;
    }
    int next = end;
    if (end < total && text[end] != '\n' && last_space > start) {
      end = last_space;  // break at the space, drop it
      next = last_space + 1;
    } else if (end < total && text[end] == '\n') {
      next = end + 1;
    }
    out[n++] = TextLine{static_cast<uint16_t>(start), static_cast<uint16_t>(end - start)};
    start = next;
  }
  return n;
}

}  // namespace pif::world
