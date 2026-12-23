#include "policy.h"

namespace pif::winconvert {

namespace {
constexpr char kTmp[] = ".tmp";

bool ends_with(const std::string& s, const std::string& tail) {
  return s.size() > tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

// map_ + three or four digits + .pak
bool is_map_pack(const std::string& n) {
  if (n.size() < 11 || n.size() > 12 || n.compare(0, 4, "map_") != 0 || !ends_with(n, ".pak")) return false;
  for (size_t i = 4; i < n.size() - 4; ++i)
    if (n[i] < '0' || n[i] > '9') return false;
  return true;
}

// The number after `word` at the start of s; false if there is none below count.
bool numbered(const std::string& s, const std::string& word, size_t count, size_t* index, size_t* end) {
  if (s.compare(0, word.size(), word) != 0 || s.size() <= word.size()) return false;
  const char c = s[word.size()];
  if (c < '0' || c > '9' || static_cast<size_t>(c - '0') >= count) return false;
  *index = static_cast<size_t>(c - '0');
  *end = word.size() + 1;
  return true;
}
}  // namespace

bool is_output(const std::string& name) {
  static const char* const kNames[] = {"data.pak", "mons.pak",     "audio.pak",     "ui.pak",
                                       "wear.pak", "dex.pak", "battle.pak", "mons.scratch", "sprites.stamp", "convert.stamp"};
  const std::string base = ends_with(name, kTmp) ? name.substr(0, name.size() - 4) : name;
  for (const char* n : kNames)
    if (base == n) return true;
  return is_map_pack(base);
}

bool is_writable(const std::string& name) {
  return is_output(name) && (ends_with(name, kTmp) || name == "mons.scratch" || name == "sprites.stamp");
}

Target resolve(const std::string& text, const std::vector<std::unordered_set<std::string>>& listed,
               const std::vector<bool>& is_zip) {
  Target t;
  size_t index = 0, end = 0;
  if (text.compare(0, 4, "out/") == 0) {
    t.name = text.substr(4);
    if (is_output(t.name)) t.kind = Target::Kind::Out;
  } else if (numbered(text, "zip", is_zip.size(), &index, &end)) {
    if (end == text.size() && is_zip[index]) t.kind = Target::Kind::Zip, t.source = index;
  } else if (numbered(text, "game", is_zip.size(), &index, &end)) {
    if (is_zip[index] || end >= text.size() || text[end] != '/') return t;
    t.name = text.substr(end + 1);
    if (index < listed.size() && listed[index].count(t.name)) t.kind = Target::Kind::Game, t.source = index;
  }
  if (t.kind == Target::Kind::None) t.name.clear();
  return t;
}

std::string printable(const std::string& text, size_t max) {
  std::string o;
  for (const char c : text) {
    if (o.size() >= max) {
      while (!o.empty() && (static_cast<unsigned char>(o.back()) & 0xC0) == 0x80) o.pop_back();  // a cut UTF-8 character
      if (!o.empty() && static_cast<unsigned char>(o.back()) >= 0xC0) o.pop_back();
      return o + "...";
    }
    const unsigned char u = static_cast<unsigned char>(c);
    o += u < 0x20 || u == 0x7F ? ' ' : c;
  }
  return o;
}

}  // namespace pif::winconvert
