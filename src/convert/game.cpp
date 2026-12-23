#include "convert/game.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "convert/game_data.h"
#include "convert/limits.h"

namespace pif::convert {

bool Game::open() {
  key_ = read_xor_key(files_);
  if (!literals_.load(files_)) {
    error_ = "cannot read Data/Scripts";
    return false;
  }
  return true;
}

const Marshal* Game::load(const std::string& rel) {
  auto it = docs_.find(rel);
  if (it == docs_.end()) {
    auto d = std::make_unique<Doc>();
    d->ok = load_marshal(files_, "Data/" + rel, key_, &d->buf, &d->m);
    d->buf.clear();
    d->buf.shrink_to_fit();
    if (!d->ok) error_ = "Data/" + rel + ": " + (d->m.error().empty() ? "missing" : d->m.error());
    it = docs_.emplace(rel, std::move(d)).first;
  }
  return it->second->ok ? &it->second->m : nullptr;
}

// Only the two most recent maps stay decoded: a map's Marshal tree is up to
// 30,000 nodes, and the converter walks every in-scope map more than once.
const Marshal* Game::map(int id) {
  char name[32];
  std::snprintf(name, sizeof name, "Map%03d.rxdata", id);
  auto pos = std::find(recent_maps_.begin(), recent_maps_.end(), std::string(name));
  if (pos != recent_maps_.end()) recent_maps_.erase(pos);
  recent_maps_.push_back(name);
  if (recent_maps_.size() > 2) {
    docs_.erase(recent_maps_.front());
    recent_maps_.erase(recent_maps_.begin());
  }
  return load(name);
}

bool Game::map_size(int id, int64_t* w, int64_t* h) {
  auto it = map_sizes_.find(id);
  if (it == map_sizes_.end()) {
    char name[32];
    std::snprintf(name, sizeof name, "Data/Map%03d.rxdata", id);
    Doc d;
    std::pair<int64_t, int64_t> wh{0, 0};
    if (load_marshal(files_, name, key_, &d.buf, &d.m))
{
      const MNode& r = d.m.root();
      wh = {to_i(d.m.ivar(r, "width")), to_i(d.m.ivar(r, "height"))};
      map_tilesets_[id] = to_i(d.m.ivar(r, "tileset_id"));
    }
    it = map_sizes_.emplace(id, wh).first;
  }
  *w = it->second.first;
  *h = it->second.second;
  return *w != 0 && *h != 0;
}

int64_t Game::map_tileset(int id) {
  int64_t w, h;
  map_size(id, &w, &h);
  auto it = map_tilesets_.find(id);
  return it == map_tilesets_.end() ? 0 : it->second;
}

bool Game::image(const std::string& dir, const std::string& name, Image* out) const {
  std::vector<uint8_t> buf;
  if (!files_.read("Graphics/" + dir + "/" + name + ".png", buf)) return false;
  std::string err;
  if (decode_png(buf.data(), buf.size(), out, &err)) return true;
  std::fprintf(stderr, "Graphics/%s/%s.png: %s\n", dir.c_str(), name.c_str(), err.c_str());
  return false;
}

const Image* Game::tileset_sheet(const std::string& name) {
  if (name.empty()) return nullptr;
  if (sheet_name_ == name) return &sheet_;
  sheet_ = Image{};
  sheet_name_.clear();
  std::vector<uint8_t> buf;
  const std::string rel = "Graphics/Tilesets/" + name + ".png";
  if (!files_.read(rel, buf)) return nullptr;
  std::string err;
  int w = 0, h = 0;
  const bool ok = decode_png_rows(buf.data(), buf.size(), &w, &h, [&](int y, const uint8_t* row) {
    if (sheet_.empty()) sheet_ = Image(w / 2, h / 2);
    if ((y & 1) || y / 2 >= sheet_.h) return true;
    uint8_t* out = &sheet_.rgba[static_cast<size_t>(y / 2) * sheet_.w * 4];
    for (int x = 0; x < sheet_.w; ++x) std::memcpy(out + x * 4, row + x * 8, 4);
    return true;
  }, &err);
  if (!ok || sheet_.empty()) {
    std::fprintf(stderr, "%s: %s\n", rel.c_str(), err.c_str());
    sheet_ = Image{};
    return nullptr;
  }
  sheet_name_ = name;
  return &sheet_;
}

const std::vector<std::string>& Game::scripts() {
  if (scripts_.empty()) {
    for (const std::string& f : files_.list_recursive("Data/Scripts"))
      if (f.size() > 3 && f.compare(f.size() - 3, 3, ".rb") == 0) scripts_.push_back(f);
    std::sort(scripts_.begin(), scripts_.end());
  }
  return scripts_;
}

std::string Game::read_text(const std::string& rel) const {
  std::vector<uint8_t> buf;
  if (!files_.read(rel, buf)) return "";
  return std::string(buf.begin(), buf.end());
}

std::string Game::sprite_credits_path() const {
  for (const char* n : {"Data/sprites/Sprite_Credits.csv", "Data/sprites/Sprite Credits.csv"})
    if (files_.exists(n)) return n;
  return "Data/sprites/Sprite_Credits.csv";
}

bool truthy(const MNode& n) { return n.type != MType::Nil && n.type != MType::False; }

int64_t to_i(const MNode& n) {
  switch (n.type) {
    case MType::Int: return n.i;
    case MType::Float: return std::fabs(n.f) < 9e18 ? static_cast<int64_t>(n.f) : 0;  // false for NaN too
    case MType::String: return std::strtoll(n.s.c_str(), nullptr, 10);
    default: return 0;
  }
}

bool sym_is(const MNode& n, const char* s) { return n.type == MType::Symbol && n.s == s; }

namespace {
// `o` grows to at most kMaxInspect or so, and `depth` levels: an array may hold
// itself, or one array many times over.
void inspect(const Marshal& m, const MNode& n, int depth, std::string* out);

void inspect_items(const Marshal& m, const MNode& n, int depth, std::string* o) {
  const bool hash = n.type == MType::Hash;
  *o += hash ? '{' : '[';
  const size_t count = hash ? n.pairs.size() : n.items.size();
  for (size_t k = 0; k < count && o->size() < kMaxInspect; ++k) {
    if (k) *o += ", ";
    if (hash) {
      inspect(m, m.at(n.pairs[k].first), depth + 1, o);
      *o += "=>";
      inspect(m, m.at(n.pairs[k].second), depth + 1, o);
    } else {
      inspect(m, m.at(n.items[k]), depth + 1, o);
    }
  }
  *o += hash ? '}' : ']';
}

void inspect(const Marshal& m, const MNode& n, int depth, std::string* out) {
  switch (n.type) {
    case MType::String: {
      std::string& o = *out;
      o += '"';
      for (char c : n.s) {
        if (c == '"' || c == '\\') o += '\\', o += c;
        else if (c == '\n') o += "\\n";
        else if (c == '\t') o += "\\t";
        else if (c == '\r') o += "\\r";
        else if (c == '#') o += '#';
        else o += c;
      }
      o += '"';
      return;
    }
    case MType::Symbol: *out += ":" + n.s; return;
    case MType::Nil: *out += "nil"; return;
    case MType::Array:
    case MType::Hash:
      if (depth > 16) *out += n.type == MType::Hash ? "{...}" : "[...]";
      else inspect_items(m, n, depth, out);
      return;
    default: *out += to_s(m, n);
  }
}
}  // namespace

std::string to_s(const Marshal& m, const MNode& n) {
  switch (n.type) {
    case MType::Nil: return "";
    case MType::True: return "true";
    case MType::False: return "false";
    case MType::Int: return std::to_string(n.i);
    case MType::Float: {
      char buf[64];
      std::snprintf(buf, sizeof buf, "%.17g", n.f);
      return buf;
    }
    case MType::String:
    case MType::Symbol: return n.s;
    case MType::Array:
    case MType::Hash: {
      std::string o;
      inspect_items(m, n, 0, &o);
      return o;
    }
    default: return "#<" + n.cls + ">";
  }
}

std::string credit_name(std::string s) {
  auto space = [](char c) { return c == ' ' || (c >= '\t' && c <= '\r'); };
  // .sub(/#\d*\s*\z/, ""): the first '#' from which only digits then spaces follow.
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] != '#') continue;
    size_t j = i + 1;
    while (j < s.size() && s[j] >= '0' && s[j] <= '9') j++;
    while (j < s.size() && space(s[j])) j++;
    if (j == s.size()) {
      s.resize(i);
      break;
    }
  }
  size_t a = 0, z = s.size();
  while (a < z && (space(s[a]) || s[a] == '\0')) a++;
  while (z > a && (space(s[z - 1]) || s[z - 1] == '\0')) z--;
  return s.substr(a, z - a);
}

std::string scrub_utf8(const std::string& s) {
  std::string o;
  const size_t n = s.size();
  for (size_t i = 0; i < n;) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    size_t len = c < 0x80 ? 1 : (c >= 0xC2 && c <= 0xDF) ? 2 : (c >= 0xE0 && c <= 0xEF) ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
    if (len == 1) {
      o += s[i++];
      continue;
    }
    size_t ok = 0;  // bytes of a valid prefix
    if (len) {
      ok = 1;
      for (size_t k = 1; k < len && i + k < n; ++k) {
        const unsigned char d = static_cast<unsigned char>(s[i + k]);
        unsigned char lo = 0x80, hi = 0xBF;
        if (k == 1) {
          if (c == 0xE0) lo = 0xA0;
          else if (c == 0xED) hi = 0x9F;
          else if (c == 0xF0) lo = 0x90;
          else if (c == 0xF4) hi = 0x8F;
        }
        if (d < lo || d > hi) break;
        ++ok;
      }
    }
    if (len && ok == len) {
      o.append(s, i, len);
      i += len;
    } else {
      o += "\xEF\xBF\xBD";
      i += ok ? ok : 1;
    }
  }
  return o;
}

uint32_t StringTable::add(const std::string& raw) {
  const std::string s = scrub_utf8(raw);
  auto it = index_.find(s);
  if (it != index_.end()) return it->second;
  const uint32_t off = static_cast<uint32_t>(base_ + bytes_.size());
  bytes_.insert(bytes_.end(), s.begin(), s.end());
  bytes_.push_back(0);
  index_.emplace(s, off);
  return off;
}

}  // namespace pif::convert
