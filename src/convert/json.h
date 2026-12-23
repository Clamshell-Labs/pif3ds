#pragma once
// The JSON the game's data files are made of: just enough of a parser to read
// them once, front to back, without building a tree (a 23 MB file has to fit
// next to it on the 3DS). Hostile input ends in ok = false.
#include <cctype>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pif::convert {

struct Json {
  std::string_view s;
  size_t p = 0;
  bool ok = true;

  void space() {
    while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\r' || s[p] == '\n')) ++p;
  }
  bool take(char c) {
    space();
    if (p >= s.size() || s[p] != c) return false;
    ++p;
    return true;
  }
  unsigned hex4() {
    unsigned v = 0;
    for (int i = 0; i < 4; ++i, ++p) {
      const char c = p < s.size() ? s[p] : 0;
      if (!std::isxdigit(static_cast<unsigned char>(c))) {
        ok = false;
        return 0;
      }
      v = v * 16 + static_cast<unsigned>(c <= '9' ? c - '0' : (c | 32) - 'a' + 10);
    }
    return v;
  }
  std::string string() {
    std::string out;
    if (!take('"')) {
      ok = false;
      return out;
    }
    while (ok && p < s.size() && s[p] != '"') {
      if (s[p] != '\\') {
        out += s[p++];
        continue;
      }
      const char c = p + 1 < s.size() ? s[p + 1] : 0;
      p += 2;
      switch (c) {
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'u': {
          unsigned u = hex4();
          if (u >= 0xD800 && u < 0xDC00 && s.compare(p, 2, "\\u") == 0) {
            p += 2;
            u = 0x10000 + ((u - 0xD800) << 10) + (hex4() - 0xDC00);
          }
          if (u < 0x80) out += static_cast<char>(u);
          else if (u < 0x800) (out += static_cast<char>(0xC0 | u >> 6)) += static_cast<char>(0x80 | (u & 63));
          else {
            if (u < 0x10000) out += static_cast<char>(0xE0 | u >> 12);
            else (out += static_cast<char>(0xF0 | u >> 18)) += static_cast<char>(0x80 | (u >> 12 & 63));
            (out += static_cast<char>(0x80 | (u >> 6 & 63))) += static_cast<char>(0x80 | (u & 63));
          }
          break;
        }
        case 0: ok = false; break;
        default: out += c;
      }
    }
    if (p >= s.size()) ok = false;
    ++p;
    return out;
  }
  // Text of a string or number; "" for null, false, true and anything nested.
  std::string value(int depth) {
    space();
    const char c = p < s.size() ? s[p] : 0;
    if (c == '"') return string();
    if (c == '{' || c == '[') {
      const char end = c == '{' ? '}' : ']';
      ++p;
      if (take(end)) return "";
      do {
        if (c == '{') {
          string();
          if (!take(':')) ok = false;
        }
        if (depth > 16) ok = false;
        if (ok) value(depth + 1);
      } while (ok && take(','));
      if (!take(end)) ok = false;
      return "";
    }
    const size_t from = p;
    while (p < s.size() && (std::isalnum(static_cast<unsigned char>(s[p])) || s[p] == '-' || s[p] == '+' || s[p] == '.')) ++p;
    if (p == from) ok = false;
    return std::isalpha(static_cast<unsigned char>(c)) ? std::string() : std::string(s.substr(from, p - from));
  }
};

// A list of flat objects, as Data/outfits/*.json and Data/pokedex/dex.json are: each
// member as text, a number as written, anything nested as "".
struct JsonRow {
  std::vector<std::pair<std::string, std::string>> members;
  std::string get(const char* key) const {  // the last one wins; "" = none
    std::string v;
    for (const auto& [k, value] : members)
      if (k == key) v = value;
    return v;
  }
};

// Calls row(const JsonRow&, size_t end of that object in text) for each; it
// returns false to stop. False if it stopped or the text isn't such a list.
template <typename F>
bool each_json_row(std::string_view text, F&& row) {
  Json j{text};
  if (!j.take('[')) return false;
  if (j.take(']')) return true;
  do {
    if (!j.take('{')) return false;
    JsonRow r;
    if (!j.take('}')) {
      do {
        std::string key = j.string();
        if (!j.take(':')) return false;
        std::string value = j.value(0);
        r.members.emplace_back(std::move(key), std::move(value));
      } while (j.ok && j.take(','));
      if (!j.take('}')) return false;
    }
    if (!j.ok || !row(static_cast<const JsonRow&>(r), j.p)) return false;
  } while (j.take(','));
  return j.take(']') && j.ok;
}

inline bool parse_json_rows(std::string_view text, std::vector<JsonRow>* out) {
  return each_json_row(text, [&](const JsonRow& r, size_t) {
    out->push_back(r);
    return true;
  });
}

}  // namespace pif::convert
