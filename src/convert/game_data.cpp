#include "convert/game_data.h"

#include <cctype>
#include <cstdlib>
#include <cstring>

namespace pif::convert {

namespace {
// The first 'NAME = "x"' or "NAME = 'x'" in text, or "".
std::string string_constant(const std::string& text, const char* name) {
  size_t pos = 0;
  const size_t nlen = std::strlen(name);
  while ((pos = text.find(name, pos)) != std::string::npos) {
    const bool word_start = pos == 0 || !(std::isalnum(static_cast<unsigned char>(text[pos - 1])) || text[pos - 1] == '_');
    size_t p = pos + nlen;
    pos = p;
    if (!word_start || (p < text.size() && (std::isalnum(static_cast<unsigned char>(text[p])) || text[p] == '_'))) continue;
    while (p < text.size() && text[p] == ' ') ++p;
    if (p >= text.size() || text[p] != '=') continue;
    ++p;
    while (p < text.size() && text[p] == ' ') ++p;
    if (p >= text.size() || (text[p] != '"' && text[p] != '\'')) continue;
    const char q = text[p];
    const size_t end = text.find(q, p + 1);
    if (end == std::string::npos) return "";
    return text.substr(p + 1, end - p - 1);
  }
  return "";
}

std::string as_text(const std::vector<uint8_t>& b) { return std::string(b.begin(), b.end()); }

std::string trim(std::string s) {
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
  size_t i = 0;
  while (i < s.size() && (s[i] == ' ' || s[i] == '\xEF' || s[i] == '\xBB' || s[i] == '\xBF')) ++i;
  return s.substr(i);
}

std::string find_script(const GameFiles& files, const char* basename_lower) {
  for (const std::string& f : files.list_recursive("Data/Scripts")) {
    const std::string l = lower_path(f);
    const size_t slash = l.rfind('/');
    if (l.compare(slash + 1, std::string::npos, basename_lower) == 0) return f;
  }
  return "";
}
}  // namespace

GameVersion read_game_version(const GameFiles& files) {
  GameVersion v;
  std::vector<uint8_t> b;
  if (files.read("Data/VERSION", b)) v.data_file = trim(as_text(b));
  const std::string settings = find_script(files, "001_settings.rb");
  if (!settings.empty() && files.read(settings, b)) {
    const std::string t = as_text(b);
    v.game = string_constant(t, "GAME_VERSION_NUMBER");
    if (v.game.empty()) v.game = string_constant(t, "GAME_VERSION");
  }
  return v;
}

std::vector<uint8_t> read_xor_key(const GameFiles& files) {
  std::vector<uint8_t> key;
  for (const std::string& f : files.list_recursive("Data/Scripts")) {
    if (lower_path(f).find("encryption") == std::string::npos) continue;
    std::vector<uint8_t> b;
    if (!files.read(f, b)) continue;
    const std::string t = as_text(b);
    size_t p = t.find("ENCRYPTION_KEY");
    if (p == std::string::npos) continue;
    p = t.find('[', p);
    const size_t end = t.find(']', p);
    if (p == std::string::npos || end == std::string::npos) continue;
    for (size_t i = p + 1; i < end;) {
      if (std::isdigit(static_cast<unsigned char>(t[i]))) {
        char* stop = nullptr;
        const long v = std::strtol(t.c_str() + i, &stop, 0);  // 0x.. or decimal
        key.push_back(static_cast<uint8_t>(v));
        i = static_cast<size_t>(stop - t.c_str());
      } else {
        ++i;
      }
    }
    if (!key.empty()) return key;
  }
  return key;
}

bool load_marshal(const GameFiles& files, const std::string& rel, const std::vector<uint8_t>& key,
                  std::vector<uint8_t>* buf, Marshal* m) {
  if (!files.read(rel, *buf)) {
    m->parse(nullptr, 0);
    return false;
  }
  if (buf->size() >= 2 && !((*buf)[0] == 4 && (*buf)[1] == 8) && !key.empty())
    for (size_t i = 0; i < buf->size(); ++i) (*buf)[i] ^= key[i % key.size()];
  return m->parse(buf->data(), buf->size());
}

}  // namespace pif::convert
