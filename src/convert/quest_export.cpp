#include "convert/quest_export.h"

#include <cctype>
#include <map>
#include <regex>

#include "convert/limits.h"
#include "core/symbol.h"

namespace pif::convert {

namespace {
struct Quest {
  std::string name, desc, place, sprite;
  int kind = 0;
};

std::string text_of(const std::string& s) {
  std::string t;
  for (size_t i = 0; i < s.size(); ++i) t += s[i] == '\\' && i + 1 < s.size() ? s[++i] : s[i];
  const size_t p = t.find(" ({1}/{2})");
  if (p != std::string::npos) t.erase(p, 10);
  while (!t.empty() && std::isspace(static_cast<unsigned char>(t.back()))) t.pop_back();
  size_t b = 0;
  while (b < t.size() && std::isspace(static_cast<unsigned char>(t[b]))) ++b;
  return t.substr(b);
}

// By id hash; the first of an id counts.
std::map<uint32_t, Quest> quests(Game& game) {
  static const char* const kKinds[] = {"HotelQuest", "FieldQuest", "LegendaryQuest", "TRQuest", "MainQuest"};
  static const std::regex line_re(
      R"~(^\s*"(\w+)"\s*=>\s*Quest\.new\(\s*"\w+",\s*_INTL\("((?:[^"\\]|\\.)*)"\),\s*_INTL\("((?:[^"\\]|\\.)*)"[^"]*"([^"]*)",\s*_INTL\("([^"]*)"\),\s*(\w+)Color\))~");
  std::map<uint32_t, Quest> list;
  for (const std::string& f : game.scripts()) {
    const std::string base = f.substr(f.rfind('/') + 1);
    if (base != "Quests.rb" && base != "TRQuests.rb") continue;
    const std::string src = scrub_utf8(game.read_text(f));
    for (size_t at = 0; at < src.size();) {
      size_t e = src.find('\n', at);
      if (e == std::string::npos) e = src.size();
      const std::string line = src.substr(at, e - at);
      at = e + 1;
      std::smatch m;
      if (line.find("Quest.new(") == std::string::npos || line.size() > kMaxEventScript || !std::regex_search(line, m, line_re)) continue;
      Quest q{text_of(m[2]), text_of(m[3]), text_of(m[5]), m[4], 0};
      for (int k = 0; k < 5; ++k)
        if (m[6] == kKinds[k]) q.kind = k;
      list.emplace(pif::symbol_hash(m[1].str().c_str()), std::move(q));
    }
  }
  return list;
}

// The sheet of a quest giver: a plain name in Graphics/Characters. Its frames
// are a quarter each way, at half size on this screen.
bool sheet(Game& game, const std::string& name, int* frame_w, int* frame_h) {
  if (name.empty() || name.find_first_of("/\\.") != std::string::npos) return false;
  std::vector<uint8_t> b;
  if (!game.files().read("Graphics/Characters/" + name + ".png", b) || b.size() < 24) return false;
  auto be32 = [&](size_t at) { return static_cast<uint32_t>(b[at]) << 24 | b[at + 1] << 16 | b[at + 2] << 8 | b[at + 3]; };
  const uint32_t w = be32(16), h = be32(20);
  if (w < 8 || h < 8 || w > 512 || h > 512) return false;
  *frame_w = static_cast<int>(w / 8);
  *frame_h = static_cast<int>(h / 8);
  return true;
}
}  // namespace

std::vector<uint8_t> quest_record(Game& game) {
  const std::map<uint32_t, Quest> list = quests(game);
  Bytes index, strings;
  const size_t base = 4 + 16 * list.size();
  auto add = [&](const std::string& s) {
    const uint32_t at = static_cast<uint32_t>(base + strings.b.size());
    strings.raw(std::vector<uint8_t>(s.begin(), s.end())).u8(0);
    return at;
  };
  for (const auto& [id, q] : list) {
    const uint32_t name = add(q.name), desc = add(q.desc);
    index.u32(id).u32(name).u32(desc).u8(q.kind).u8(0).u8(0).u8(0);
  }
  Bytes out;
  out.u16(static_cast<int64_t>(list.size())).u16(0).raw(index.b).raw(strings.b);
  return out.b;
}

std::vector<uint8_t> quest_log_record(Game& game) {
  const std::map<uint32_t, Quest> list = quests(game);
  Bytes index, strings;
  const size_t base = 4 + 12 * list.size();
  for (const auto& kv : list) {
    const Quest& q = kv.second;
    int w = 0, h = 0;
    const bool seen = sheet(game, q.sprite, &w, &h);
    index.u32(static_cast<int64_t>(base + strings.b.size()));
    index.u32(seen ? pif::symbol_hash(("quest/" + q.sprite).c_str()) : 0).u8(w).u8(h).u16(0);
    strings.raw(std::vector<uint8_t>(q.place.begin(), q.place.end())).u8(0);
  }
  Bytes out;
  out.u16(static_cast<int64_t>(list.size())).u16(0).raw(index.b).raw(strings.b);
  return out.b;
}

std::vector<std::pair<std::string, std::string>> quest_pictures(Game& game) {
  std::vector<std::pair<std::string, std::string>> out;
  for (const auto& kv : quests(game)) {
    int w, h;
    const std::string name = "quest/" + kv.second.sprite;
    bool known = false;
    for (const auto& p : out) known |= p.first == name;
    if (!known && sheet(game, kv.second.sprite, &w, &h)) out.emplace_back(name, "Characters/" + kv.second.sprite + ".png");
  }
  return out;
}

}  // namespace pif::convert
