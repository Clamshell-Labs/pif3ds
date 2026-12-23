#include "convert/dex_export.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

#include "convert/json.h"
#include "convert/mon_export.h"
#include "convert/sprite_export.h"

namespace pif::convert {

namespace {

constexpr size_t kStep = 128;       // rows per DHED key
constexpr size_t kMaxText = 8192;   // of one entry; the longest real one has 250 characters

struct Row {
  uint32_t key, offset;
  uint16_t size;
  uint8_t pick;
};

// NUL ends a text in the pack, so none may be inside.
std::string text(std::string s) {
  s.erase(std::remove(s.begin(), s.end(), '\0'), s.end());
  s = scrub_utf8(s);
  if (s.size() > kMaxText) {
    size_t n = kMaxText;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    s.resize(n);
  }
  return s;
}

// clean_json_string: no line breaks, written out or real, and no quotes around it.
std::string clean(const std::string& in) {
  std::string s;
  for (size_t i = 0; i < in.size(); ++i) {
    if (in[i] == '\\' && i + 1 < in.size() && (in[i + 1] == 'n' || in[i + 1] == 'r' || in[i + 1] == 't')) ++i;
    else if (in[i] != '\n' && in[i] != '\r') s += in[i];
  }
  if (!s.empty() && s.front() == '"') s.erase(0, 1);
  if (!s.empty() && s.back() == '"') s.pop_back();
  return s;
}

// "25.6b.png": head 25, body 6, the drawing with letter b.
bool parse_sprite(const std::string& name, uint32_t* key, uint8_t* pick) {
  uint32_t n[2] = {0, 0};
  size_t p = 0;
  for (int k = 0; k < 2; ++k) {
    const size_t from = p;
    while (p < name.size() && name[p] >= '0' && name[p] <= '9' && p - from < 5) n[k] = n[k] * 10 + static_cast<uint32_t>(name[p++] - '0');
    if (p == from || n[k] == 0 || n[k] > 0xFFFF) return false;
    if (k == 0 && (p >= name.size() || name[p++] != '.')) return false;
  }
  const size_t dot = name.find('.', p);
  if (dot == std::string::npos || name.compare(dot, std::string::npos, ".png") != 0) return false;
  const int letter = sprite_letter(name.substr(p, dot - p));
  if (letter < 0) return false;
  *key = n[0] << 16 | n[1];
  *pick = static_cast<uint8_t>(letter + 1);
  return true;
}

}  // namespace

bool dex_pack(Game& game, const std::vector<int>& scope, PackWriter* out, int* entries) {
  // The game's own texts: category, entry, then the sentences fusions are made of.
  std::map<uint32_t, std::string> base;
  const std::set<int> wanted(scope.begin(), scope.end());
  if (const Marshal* m = game.load("species.dat"))
    for (const auto& kv : m->root().pairs) {
      const MNode& s = m->at(kv.second);
      const int64_t n = to_i(m->ivar(s, "id_number"));
      if (n <= 0 || !wanted.count(static_cast<int>(n)) || to_i(m->ivar(s, "form")) != 0) continue;
      base[static_cast<uint32_t>(pack_species(n))] =
          text(to_s(*m, m->ivar(s, "real_category"))) + '\0' + text(to_s(*m, m->ivar(s, "real_pokedex_entry"))) + '\0';
    }
  game.release_caches();
  std::vector<uint8_t> buf;
  if (game.files().read("Data/pokedex/all_entries.json", buf)) {
    Json j{std::string_view(reinterpret_cast<const char*>(buf.data()), buf.size())};
    if (!j.take('{')) return false;
    if (!j.take('}')) {
      do {
        const std::string id = j.string();
        if (!j.take(':') || !j.take('[')) return false;
        const auto it = base.find(static_cast<uint32_t>(std::strtoul(id.c_str(), nullptr, 10)));
        if (j.take(']')) continue;
        do {
          const std::string line = text(clean(j.value(0)));
          if (it != base.end() && !line.empty() && it->second.size() + line.size() < 0xFFFF) it->second += line + '\0';
        } while (j.ok && j.take(','));
        if (!j.take(']')) return false;
      } while (j.ok && j.take(','));
      if (!j.take('}') || !j.ok) return false;
    }
  }

  // The players' entries. The file is read once and its texts are packed at
  // the front of the same memory: a text is never longer than its JSON.
  std::vector<Row> rows;
  buf.clear();
  size_t end = 0;
  if (game.files().read("Data/pokedex/dex.json", buf)) {
    const std::string_view json(reinterpret_cast<const char*>(buf.data()), buf.size());
    const bool ok = each_json_row(json, [&](const JsonRow& r, size_t read) {
      Row row{};
      if (!parse_sprite(r.get("sprite"), &row.key, &row.pick)) return true;
      if (!wanted.count(static_cast<int>(row.key >> 16)) || !wanted.count(static_cast<int>(row.key & 0xFFFF))) return true;
      const std::string entry = text(r.get("entry")), author = text(r.get("author"));
      const size_t size = entry.size() + author.size() + 2;
      if (entry.empty() || size > 0xFFFF || end + size > read) return true;
      std::memcpy(buf.data() + end, entry.c_str(), entry.size() + 1);
      std::memcpy(buf.data() + end + entry.size() + 1, author.c_str(), author.size() + 1);
      row.offset = static_cast<uint32_t>(end);
      row.size = static_cast<uint16_t>(size);
      rows.push_back(row);
      end += size;
      return true;
    });
    if (!ok) return false;
  }
  *entries = static_cast<int>(rows.size());
  buf.resize(end);
  for (const auto& [key, blob] : base) {
    rows.push_back({key, static_cast<uint32_t>(buf.size()), static_cast<uint16_t>(blob.size()), 0});
    buf.insert(buf.end(), blob.begin(), blob.end());
  }
  std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.key != b.key ? a.key < b.key : a.pick < b.pick; });
  Bytes heads, index;
  heads.u32(static_cast<int64_t>(rows.size()));
  for (size_t i = 0; i < rows.size(); ++i) {
    if (i % kStep == 0) heads.u32(rows[i].key);
    index.u32(rows[i].key).u32(rows[i].offset).u16(rows[i].size).u8(rows[i].pick).u8(0);
  }
  return out->add("DHED", std::move(heads.b)) && out->add("DIDX", std::move(index.b)) && out->add("DTXT", std::move(buf));
}

}  // namespace pif::convert
