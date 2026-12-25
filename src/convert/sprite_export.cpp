#include "convert/sprite_export.h"

#include <zlib.h>

#include "convert/fs.h"
#include "convert/limits.h"
#include "core/crc32.h"

#ifndef _WIN32
#include <unistd.h>
#endif

#include <algorithm>
#include <cstring>
#include <cstdio>
#include <set>
#include <unordered_map>

namespace pif::convert {

namespace {

constexpr int kSize = 96;
constexpr uint32_t kMaxBlob = 64 * 1024;  // 96x96 bytes and a palette, even if zlib makes it bigger
constexpr int kCustomCols = 20;
constexpr int kAutogenCols = 10;
constexpr int kBaseCols = 10;
const char* const kCustomDir = "Graphics/CustomBattlers/spritesheets/spritesheets_custom";
const char* const kAutogenDir = "Graphics/Battlers/spritesheets_autogen";
const char* const kBaseDir = "Graphics/CustomBattlers/spritesheets/spritesheets_base";

bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_lower(char c) { return c >= 'a' && c <= 'z'; }
bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r'; }

// On the card, not in a buffer, so that a journal entry never names sprites that aren't there.
bool sync_file(std::FILE* f) {
  if (std::fflush(f) != 0) return false;
#ifndef _WIN32
  return fsync(fileno(f)) == 0;
#else
  return true;
#endif
}

// Ruby String#strip (ASCII whitespace; trailing NULs too).
std::string strip(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && is_space(s[a])) a++;
  while (b > a && (is_space(s[b - 1]) || s[b - 1] == '\0')) b--;
  return s.substr(a, b - a);
}

// Each line without its '\n'. The credits are ~250,000 lines: never all at once.
template <typename F>
void each_line(const std::vector<uint8_t>& buf, F&& f) {
  const char* p = reinterpret_cast<const char*>(buf.data());
  for (size_t start = 0; start < buf.size();) {
    const void* nl = std::memchr(p + start, '\n', buf.size() - start);
    const size_t end = nl ? static_cast<size_t>(static_cast<const char*>(nl) - p) : buf.size();
    f(std::string(p + start, end - start));
    start = end + 1;
  }
}

// String#split(",") (trailing empty fields dropped), up to limit fields (0 = no limit).
std::vector<std::string> split_commas(const std::string& s, size_t limit) {
  std::vector<std::string> out;
  size_t start = 0;
  for (size_t i = 0; i < s.size(); i++) {
    if (limit && out.size() + 1 == limit) break;
    if (s[i] == ',') {
      out.push_back(s.substr(start, i - start));
      start = i + 1;
    }
  }
  out.push_back(s.substr(start));
  if (!limit) {
    while (!out.empty() && out.back().empty()) out.pop_back();
  }
  return out;
}

}  // namespace

int sprite_letter(const std::string& letters) {
  int n = 0;
  for (char c : letters) {
    if (!is_lower(c)) return -1;
    n = n * 26 + (c - 'a' + 1);
    if (n > 253) return -1;
  }
  return n;
}

std::string sprite_letters(int letter) {
  std::string s;
  for (; letter > 0; letter = (letter - 1) / 26) s.insert(s.begin(), static_cast<char>('a' + (letter - 1) % 26));
  return s;
}

SpriteExport::SpriteExport(Game& game, std::vector<int> scope, std::vector<int> heads)
    : game_(game), heads_(std::move(heads)) {
  for (int n : scope) (n >= kTripleId ? triples_ : scope_).push_back(n);
  if (heads_.empty()) heads_ = scope_;
}

namespace {
enum Status : uint8_t { kNoRow = 0, kMain, kTemp, kOther };

// "25.6b" or "25b" as key and letter.
bool parse_name(const std::string& s, size_t* end, uint32_t* key, uint8_t* letter) {
  size_t i = 0;
  uint32_t n[2] = {0, 0};
  int parts = 0;
  for (; parts < 2; ++parts) {
    const size_t at = i;
    while (i < s.size() && is_digit(s[i]) && i - at < 6) n[parts] = n[parts] * 10 + static_cast<uint32_t>(s[i++] - '0');
    if (i == at || n[parts] == 0 || n[parts] > 0xFFFF) return false;
    if (parts == 1 || i >= s.size() || s[i] != '.' || i + 1 >= s.size() || !is_digit(s[i + 1])) break;
    ++i;
  }
  const size_t at = i;
  while (i < s.size() && is_lower(s[i])) ++i;
  const int l = sprite_letter(s.substr(at, i - at));
  if (l < 0) return false;
  *key = n[0] << 16 | n[1];
  *letter = static_cast<uint8_t>(l);
  *end = i;
  return true;
}
}  // namespace

std::vector<SpriteExport::Drawing>::iterator SpriteExport::first_drawing(uint32_t key) {
  return std::lower_bound(drawings_.begin(), drawings_.end(), key, [](const Drawing& d, uint32_t k) { return d.key < k; });
}

const SpriteExport::Drawing* SpriteExport::find_drawing(uint32_t key, uint8_t letter) {
  for (auto it = first_drawing(key); it != drawings_.end() && it->key == key; ++it)
    if (it->letter == letter) return &*it;
  return nullptr;
}

// The drawings the game has of the species in scope, and who made them. The
// lists name about 250,000, so this stays at 8 bytes each (3DS memory).
void SpriteExport::load_index() {
  const std::set<int> bodies(scope_.begin(), scope_.end()), heads(heads_.begin(), heads_.end());
  auto wanted = [&](uint32_t key) {
    const int head = static_cast<int>(key >> 16), body = static_cast<int>(key & 0xFFFF);
    return heads.count(head) && (body == 0 || bodies.count(body));
  };
  std::vector<uint8_t> buf;
  for (const char* list : {"Data/sprites/CUSTOM_SPRITES", "Data/sprites/BASE_SPRITES"}) {
    if (!game_.files().read(list, buf)) continue;
    each_line(buf, [&](const std::string& raw) {
      const std::string line = strip(raw);
      size_t end;
      Drawing d{};
      if (parse_name(line, &end, &d.key, &d.letter) && line.compare(end, 4, ".png") == 0 && wanted(d.key)) drawings_.push_back(d);
    });
  }
  for (int h : heads_) drawings_.push_back({static_cast<uint32_t>(h) << 16, 0, kNoRow, 0});  // unfused: always there
  auto less = [](const Drawing& a, const Drawing& b) { return a.key != b.key ? a.key < b.key : a.letter < b.letter; };
  std::sort(drawings_.begin(), drawings_.end(), less);
  drawings_.erase(std::unique(drawings_.begin(), drawings_.end(),
                              [](const Drawing& a, const Drawing& b) { return a.key == b.key && a.letter == b.letter; }),
                  drawings_.end());
  if (!game_.files().read(game_.sprite_credits_path(), buf)) return;
  std::unordered_map<std::string, uint16_t> ids;
  each_line(buf, [&](const std::string& line) {
    size_t end;
    uint32_t key;
    uint8_t letter;
    if (!parse_name(line, &end, &key, &letter)) return;
    if (end < line.size() && line[end] != ',') {
      if (strip(line.substr(end)).size()) return;
    }
    auto it = first_drawing(key);
    while (it != drawings_.end() && it->key == key && it->letter != letter) ++it;
    if (it == drawings_.end() || it->key != key) return;
    const std::vector<std::string> row = split_commas(line, 0);
    const std::string status = row.size() > 2 ? strip(row[2]) : std::string();
    it->status = status == "main" ? kMain : status == "temp" ? kTemp : kOther;
    const std::vector<std::string> f = split_commas(scrub_utf8(line), 3);
    const std::string artist = f.size() > 1 ? credit_name(f[1]) : std::string();
    if (artist.empty()) return;
    auto [id, added] = ids.emplace(artist, static_cast<uint16_t>(names_.size() + 1));
    if (added) {
      if (names_.size() >= 0xFFFF) return;
      names_.push_back(artist);
    }
    it->artist = id->second;
  });
}

bool SpriteExport::custom_letter(int head, int body, uint8_t* letter) {
  const uint32_t key = static_cast<uint32_t>(head) << 16 | static_cast<uint32_t>(body);
  const Drawing* main = nullptr;
  const Drawing* temp = nullptr;
  int n = 0;
  const Drawing* only = nullptr;
  for (auto it = first_drawing(key); it != drawings_.end() && it->key == key; ++it, ++n) {
    if (it->status == kMain && !main) main = &*it;
    if (it->status == kTemp && !temp) temp = &*it;
    only = &*it;
  }
  const Drawing* d = main ? main : temp;
  // A sprite listed without a credits row still exists; use it if it is the only one.
  if (!d && n == 1 && only->letter == 0 && only->status == kNoRow) d = only;
  if (!d) return false;
  const std::string h = std::to_string(head);
  if (!game_.exists(std::string(kCustomDir) + "/" + h + "/" + h + sprite_letters(d->letter) + ".png")) return false;
  *letter = d->letter;
  return true;
}

// Holds one 96-px band of the sheet at a time (a whole custom sheet is 21 MB
// as RGBA), and only of the bands with cells asked for.
bool SpriteExport::read_cells(const std::string& rel, int cols, const std::vector<int>& want,
                              const std::function<void(int, Made&&)>& cell) {
  std::map<int, std::vector<int>> bands;
  for (int n : want) bands[n / cols].push_back(n);
  std::vector<uint8_t> buf;
  if (bands.empty() || !game_.files().read(rel, buf)) return true;
  const int last = bands.rbegin()->first;
  Image band_px;
  std::vector<uint8_t> px(kSize * kSize * 4);
  bool ok = true;
  int w = 0, h = 0;
  std::string err;
  decode_png_rows(buf.data(), buf.size(), &w, &h, [&](int y, const uint8_t* row) {
    const int band = y / kSize;
    if (band > last || !ok) return false;
    const auto it = bands.find(band);
    if (it == bands.end()) return true;
    if (band_px.empty()) band_px = Image(w, kSize);
    std::memcpy(band_px.rgba.data() + static_cast<size_t>(y % kSize) * w * 4, row, static_cast<size_t>(w) * 4);
    // A band only partly inside the sheet counts as missing, like Ruby's bounds check.
    if (y % kSize != kSize - 1) return true;
    for (int n : it->second) {
      const int x = (n % cols) * kSize;
      if (x + kSize > w) continue;
      bool any = false;
      for (int r = 0; r < kSize; r++) {
        const uint8_t* src = band_px.rgba.data() + (static_cast<size_t>(r) * w + x) * 4;
        std::copy(src, src + kSize * 4, px.data() + r * kSize * 4);
      }
      for (size_t i = 3; i < px.size() && !any; i += 4) any = px[i] != 0;
      if (!any) continue;
      Made m;
      ok = encode(px, &m.ncolors, &m.blob);
      if (!ok) return false;
      cell(n, std::move(m));
    }
    return true;
  }, &err);
  if (!err.empty()) std::fprintf(stderr, "%s: %s\n", rel.c_str(), err.c_str());
  return ok;
}

std::vector<uint8_t> SpriteExport::triple_art(int species) {
  // Giovanni's three birds and Mt. Silver's three are each drawn as one picture
  // (BattleSpriteLoader puts it on the middle one); every one
  // of them carries it, and the battle screen draws only the middle one's.
  std::vector<uint8_t> buf, out;
  if (species < kTripleId + 20 || species > kTripleId + 25) return out;
  const char* path = species <= kTripleId + 22 ? "Graphics/Battlers/special/BIRDBOSS.png"
                                               : "Graphics/Battlers/special/343.344.345.png";
  if (!game_.files().read(path, buf)) return out;
  std::string err;
  Image img;
  if (!decode_png(buf.data(), buf.size(), &img, &err) || img.w < kSize * 3 || img.h < kSize * 3) return out;
  for (int y = 0; y < kSize; ++y)
    for (int x = 0; x < kSize; ++x) {
      const uint8_t* p = img.rgba.data() + (static_cast<size_t>(y) * 3 * img.w + x * 3) * 4;
      out.insert(out.end(), p, p + 4);
    }
  return out;
}

bool SpriteExport::encode(const std::vector<uint8_t>& rgba, uint8_t* ncolors, std::vector<uint8_t>* blob) {
  const size_t npx = rgba.size() / 4;
  // A few drawings fade out in more than 255 shades: the second round makes each pixel solid or clear.
  for (int round = 0; round < 16; round++) {
    const bool hard = round >= 8;
    const int shift = round % 8;
    const uint32_t m = (0xFFu >> shift) << shift;
    const uint32_t mask = (m << 24) | (m << 16) | (m << 8) | 0xFF;
    std::unordered_map<uint32_t, uint32_t> pal;
    std::vector<uint32_t> colours{0};
    std::vector<uint8_t> idx;
    idx.reserve(npx);
    for (size_t p = 0; p < npx; p++) {
      const uint8_t* c = &rgba[p * 4];
      const uint32_t alpha = !hard ? c[3] : c[3] < 128 ? 0 : 255;
      const uint32_t px = (uint32_t(c[0]) << 24) | (uint32_t(c[1]) << 16) | (uint32_t(c[2]) << 8) | alpha;
      if (alpha < 8) {
        idx.push_back(0);
        continue;
      }
      const uint32_t q = px & mask;
      auto [it, added] = pal.emplace(q, static_cast<uint32_t>(colours.size()));
      if (added) colours.push_back(q);
      if (it->second < 256) idx.push_back(static_cast<uint8_t>(it->second));
    }
    if (colours.size() > 256) continue;
    std::vector<uint8_t> raw;
    raw.push_back(static_cast<uint8_t>(colours.size() - 1));
    for (size_t i = 1; i < colours.size(); i++) {
      const uint32_t c = colours[i];
      raw.insert(raw.end(), {uint8_t(c >> 24), uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)});
    }
    raw.insert(raw.end(), idx.begin(), idx.end());
    uLongf len = compressBound(raw.size());
    blob->resize(len);
    if (compress2(blob->data(), &len, raw.data(), raw.size(), 9) != Z_OK) return false;
    blob->resize(len);
    *ncolors = static_cast<uint8_t>(colours.size() - 1);
    return true;
  }
  return false;
}

void SpriteExport::load_previous() {
  if (previous.empty()) return;
  old_file_ = fs::open(previous, "rb");
  if (!old_file_) return;
  auto u32 = [](const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
           static_cast<uint32_t>(p[3]) << 24;
  };
  auto read_at = [&](uint32_t off, uint8_t* p, size_t n) {
    return std::fseek(old_file_, static_cast<long>(off), SEEK_SET) == 0 && std::fread(p, 1, n, old_file_) == n;
  };
  uint8_t h[16];
  uint32_t midx = 0, malt = 0, mdat = 0, mdat_size = 0;
  if (!read_at(0, h, 16) || std::memcmp(h, "PIFK", 4) != 0) return;
  const uint32_t count = u32(h + 8), toc = u32(h + 12);
  for (uint32_t i = 0; i < count && i < 16; i++) {
    uint8_t e[16];
    if (!read_at(toc + i * 16, e, 16)) return;
    if (std::memcmp(e, "MIDX", 4) == 0) midx = u32(e + 4);
    if (std::memcmp(e, "MALT", 4) == 0) malt = u32(e + 4);
    if (std::memcmp(e, "MDAT", 4) == 0) mdat = u32(e + 4), mdat_size = u32(e + 8);
  }
  if (!midx || !mdat) return;
  auto rows = [&](uint32_t at, bool alts, std::vector<Old>* out) {
    if (!at || !read_at(at, h, 8)) return;
    const uint32_t n = u32(h);
    if (n > 1000000) return;
    out->reserve(n);
    for (uint32_t i = 0; i < n; i++) {
      uint8_t e[16];
      if (std::fread(e, 1, 16, old_file_) != 16) break;
      Old o{u32(e), mdat + u32(e + 4), u32(e + 8), e[12], e[13], 0};
      if (alts) o.letter = e[12], o.source = o.key & 0xFFFF ? kCustom : kBase;
      if (o.size <= kMaxBlob && o.size <= mdat_size && u32(e + 4) <= mdat_size - o.size) out->push_back(o);
    }
  };
  rows(midx, false, &old_);
  rows(malt, true, &old_alts_);
}

const SpriteExport::Old* SpriteExport::find_old(const std::vector<Old>& in, uint32_t key, uint8_t letter) {
  auto it = std::lower_bound(in.begin(), in.end(), std::make_pair(key, letter), [](const Old& o, const std::pair<uint32_t, uint8_t>& k) {
    return o.key != k.first ? o.key < k.first : o.letter < k.second;
  });
  return it != in.end() && it->key == key && it->letter == letter ? &*it : nullptr;
}

// ---- the journal ----------------------------------------------------------
//
// Text up to a blank line: what the sprites are made from. Then one block per
// finished head: u32 head, u32 count, u32 scratch size, u32 CRC-32 of the
// entries, and the entries.

bool SpriteExport::write_journal(int head, const std::vector<Entry>& entries, size_t from) {
  if (!journal_) return true;
  if (!sync_file(scratch_)) return false;
  const size_t bytes = (entries.size() - from) * sizeof(Entry);
  const auto* p = reinterpret_cast<const uint8_t*>(entries.data() + from);
  const uint32_t block[4] = {static_cast<uint32_t>(head), static_cast<uint32_t>(entries.size() - from),
                             static_cast<uint32_t>(dat_size_), crc32_update(0, p, bytes)};
  return std::fwrite(block, sizeof block, 1, journal_) == 1 && std::fwrite(p, 1, bytes, journal_) == bytes && sync_file(journal_);
}

// Opens the scratch file and the journal, at the end of what an earlier run finished.
void SpriteExport::load_journal(std::vector<Entry>* entries, size_t* heads_done) {
  *heads_done = 0;
  const std::string text = source + "\n";
  journal_ = fs::open(journal, "r+b");
  scratch_ = journal_ ? fs::open(scratch_path_, "r+b") : nullptr;
  if (!scratch_) return;
  std::string have(text.size(), '\0');
  if (std::fseek(scratch_, 0, SEEK_END) != 0 || std::fread(&have[0], 1, have.size(), journal_) != have.size() || have != text) return;
  const long size = std::ftell(scratch_);
  long good = std::ftell(journal_);
  uint32_t block[4];
  while (*heads_done < heads_.size() && std::fread(block, sizeof block, 1, journal_) == 1) {
    if (block[0] != static_cast<uint32_t>(heads_[*heads_done]) || block[1] > 1000000 || size < 0 ||
        block[2] > static_cast<uint32_t>(size) || block[2] < dat_size_)
      break;
    std::vector<Entry> part(block[1]);
    const size_t bytes = part.size() * sizeof(Entry);
    if (std::fread(static_cast<void*>(part.data()), 1, bytes, journal_) != bytes ||
        crc32_update(0, reinterpret_cast<const uint8_t*>(part.data()), bytes) != block[3])
      break;
    entries->insert(entries->end(), part.begin(), part.end());
    dat_size_ = block[2];
    good = std::ftell(journal_);
    ++*heads_done;
  }
  if (std::fseek(journal_, good, SEEK_SET) != 0 || std::fseek(scratch_, static_cast<long>(dat_size_), SEEK_SET) != 0) {
    entries->clear();
    *heads_done = 0;
  }
}

// ---- building --------------------------------------------------------------

bool SpriteExport::put(uint32_t key, Source src, uint8_t letter, bool alternate, const Made& made, std::vector<Entry>* entries) {
  if (made.blob.empty() || dat_size_ + made.blob.size() > kMaxPackSize ||
      std::fwrite(made.blob.data(), 1, made.blob.size(), scratch_) != made.blob.size())
    return false;
  Entry e;
  e.key = key;
  e.offset = static_cast<uint32_t>(dat_size_);
  e.size = static_cast<uint32_t>(made.blob.size());
  e.source = src;
  e.ncolors = made.ncolors;
  e.letter = letter;
  e.alternate = alternate;
  dat_size_ += e.size;
  entries->push_back(e);
  return true;
}

// The same sprite from the previous pack, byte for byte.
bool SpriteExport::copy(const Old& o, uint8_t letter, bool alternate, std::vector<Entry>* entries) {
  Made m;
  m.blob.resize(o.size);
  m.ncolors = o.ncolors;
  if (std::fseek(old_file_, static_cast<long>(o.offset), SEEK_SET) != 0 ||
      std::fread(m.blob.data(), 1, m.blob.size(), old_file_) != m.blob.size())
    return false;
  report.reused++;
  return put(o.key, static_cast<Source>(o.source), letter, alternate, m, entries);
}

bool SpriteExport::build_head(int head, std::vector<Entry>* entries) {
  const std::string h = std::to_string(head);
  const uint32_t unfused = static_cast<uint32_t>(head) << 16;
  // What to decode: by custom sheet, the bodies (one decode per letter).
  std::map<int, uint8_t> letters;  // body => the letter of its main sprite
  std::map<uint8_t, std::vector<int>> sheets;
  std::set<int> fresh;  // bodies whose main sprite the previous pack doesn't have
  std::vector<int> base_cells;
  if (!find_old(old_, unfused, 0)) base_cells.push_back(0);
  for (int body : scope_) {
    const uint32_t key = unfused | static_cast<uint32_t>(body);
    uint8_t letter = 0;
    const bool custom = custom_letter(head, body, &letter);
    if (custom) letters[body] = letter;
    if (!find_old(old_, key, 0)) {
      fresh.insert(body);
      if (custom) sheets[letter].push_back(body);
    }
  }
  for (auto it = first_drawing(unfused); it != drawings_.end() && it->key >> 16 == static_cast<uint32_t>(head); ++it) {
    const int body = static_cast<int>(it->key & 0xFFFF);
    if (find_old(old_alts_, it->key, it->letter)) continue;
    if (body == 0) {
      if (it->letter) base_cells.push_back(it->letter);
    } else if (const auto main = letters.find(body); main == letters.end() || main->second != it->letter) {
      sheets[it->letter].push_back(body);
    }
  }
  if (!fresh.empty() && (base_cells.empty() || base_cells[0] != 0)) base_cells.insert(base_cells.begin(), 0);

  std::map<int, Made> base, autogen;
  std::map<std::pair<int, uint8_t>, Made> custom;  // by body, letter
  if (!read_cells(std::string(kBaseDir) + "/" + h + ".png", kBaseCols, base_cells, [&](int n, Made&& m) { base[n] = std::move(m); }))
    return false;
  for (const auto& [letter, bodies] : sheets) {
    const uint8_t l = letter;
    if (!read_cells(std::string(kCustomDir) + "/" + h + "/" + h + sprite_letters(letter) + ".png", kCustomCols, bodies,
                    [&](int n, Made&& m) { custom[{n, l}] = std::move(m); }))
      return false;
  }
  // Then the autogen sheet for the bodies still without a sprite.
  std::vector<int> rest;
  for (int body : fresh)
    if (const auto l = letters.find(body); l == letters.end() || !custom.count({body, l->second})) rest.push_back(body);
  if (!read_cells(std::string(kAutogenDir) + "/" + h + ".png", kAutogenCols, rest, [&](int n, Made&& m) { autogen[n] = std::move(m); }))
    return false;

  if (const Old* o = find_old(old_, unfused, 0)) {
    if (!copy(*o, 0, false, entries)) return false;
  } else if (base.count(0) && !put(unfused, kBase, 0, false, base[0], entries)) {
    return false;
  }
  for (int body : scope_) {
    const uint32_t key = unfused | static_cast<uint32_t>(body);
    const auto l = letters.find(body);
    const uint8_t letter = l == letters.end() ? 0 : l->second;
    Source src;
    if (const Old* o = find_old(old_, key, 0)) {
      src = static_cast<Source>(o->source);
      if (!copy(*o, letter, false, entries)) return false;
    } else {
      const Made* m;
      if (const auto c = custom.find({body, letter}); l != letters.end() && c != custom.end()) src = kCustom, m = &c->second;
      else if (autogen.count(body)) src = kAutogen, m = &autogen[body];
      else if (base.count(0)) src = kBase, m = &base[0];
      else continue;
      if (!put(key, src, letter, false, *m, entries)) return false;
    }
  }
  // The alternates, by body and letter.
  for (auto it = first_drawing(unfused); it != drawings_.end() && it->key >> 16 == static_cast<uint32_t>(head); ++it) {
    const int body = static_cast<int>(it->key & 0xFFFF);
    const auto main = letters.find(body);
    if (body == 0 ? it->letter == 0 : main != letters.end() && main->second == it->letter) continue;
    if (const Old* o = find_old(old_alts_, it->key, it->letter)) {
      if (!copy(*o, it->letter, true, entries)) return false;
      continue;
    }
    const Made* m = nullptr;
    if (body == 0) {
      if (const auto b = base.find(it->letter); b != base.end()) m = &b->second;
    } else if (const auto c = custom.find({body, it->letter}); c != custom.end()) {
      m = &c->second;
    }
    if (m && !put(it->key, body ? kCustom : kBase, it->letter, true, *m, entries)) return false;
  }
  return true;
}

bool SpriteExport::build(PackWriter* out, const std::string& scratch_path) {
  load_index();
  load_previous();
  // Blobs go to a scratch file as they're made; the pack streams them back.
  scratch_path_ = scratch_path;
  std::vector<Entry> entries;
  size_t done = 0;
  if (!journal.empty()) load_journal(&entries, &done);
  report.resumed = static_cast<int>(done);
  if (done == 0) {
    if (scratch_) std::fclose(scratch_);
    if (journal_) std::fclose(journal_);
    journal_ = nullptr;
    dat_size_ = 0;
    scratch_ = fs::open(scratch_path, "w+b");
    if (!scratch_) return false;
    if (!journal.empty() && (journal_ = fs::open(journal, "w+b")))
      std::fwrite((source + "\n").data(), 1, source.size() + 1, journal_);
  }
  bool ok = true;
  for (size_t hi = done; hi < heads_.size() && ok; ++hi) {
    if (progress && !progress(static_cast<int>(hi), static_cast<int>(heads_.size()))) {
      ok = false;
      break;
    }
    const size_t from = entries.size();
    ok = build_head(heads_[hi], &entries) && write_journal(heads_[hi], entries, from);
  }
  for (int n : triples_) {
    if (!ok) break;
    const uint32_t key = static_cast<uint32_t>(pack_species(n)) << 16;
    if (const Old* o = find_old(old_, key, 0)) {
      ok = copy(*o, 0, false, &entries);
      continue;
    }
    const std::vector<uint8_t> px = triple_art(n);
    if (px.empty()) continue;
    Made m;
    ok = encode(px, &m.ncolors, &m.blob) && put(key, kBase, 0, false, m, &entries);
  }
  if (old_file_) std::fclose(old_file_);  // the new pack may replace it
  old_file_ = nullptr;
  old_ = {};
  old_alts_ = {};
  if (!ok || std::fflush(scratch_) != 0) return false;

  std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
    return a.key != b.key ? a.key < b.key : a.alternate != b.alternate ? a.alternate < b.alternate : a.letter < b.letter;
  });
  // Artists are numbered in the order they first appear, the main sprites first.
  std::vector<uint16_t> ids(names_.size() + 1);
  std::vector<uint16_t> order;
  std::vector<uint32_t> per_artist;
  Bytes rows[2], heads, works;
  uint32_t counts[2] = {0, 0};
  std::vector<std::pair<uint16_t, uint32_t>> by_artist;
  for (int alts = 0; alts < 2; ++alts)
    for (const Entry& e : entries) {
      if (e.alternate != alts) continue;
      uint16_t author = 0;
      if (alts || e.source == kCustom || (e.key & 0xFFFF) == 0)
        if (const Drawing* d = find_drawing(e.key, e.letter); d && d->artist) {
          if (!ids[d->artist]) {
            order.push_back(d->artist);
            ids[d->artist] = static_cast<uint16_t>(order.size());
          }
          author = ids[d->artist];
          report.credited++;
        }
      rows[alts].u32(e.key).u32(e.offset).u32(e.size).u8(alts ? e.letter : e.source).u8(e.ncolors).u16(author);
      ++counts[alts];
      if (!alts && author) by_artist.emplace_back(author, e.key);
      if (alts) report.alternates++;
      else if (e.key & 0xFFFF) (e.source == kCustom ? report.custom : e.source == kAutogen ? report.autogen : report.base)++;
    }
  // MHED: where each head's rows start, so the runtime needs no index in memory.
  struct Head {
    uint32_t first[2] = {0, 0}, count[2] = {0, 0};
  };
  std::map<uint32_t, Head> table;
  uint32_t at[2] = {0, 0};
  for (const Entry& e : entries) {
    Head& hd = table[e.key >> 16];
    if (!hd.count[e.alternate]++) hd.first[e.alternate] = at[e.alternate];
    ++at[e.alternate];
  }
  heads.u32(table.size());
  for (const auto& [head, hd] : table) heads.u16(head).u16(0).u32(hd.first[0]).u32(hd.count[0]).u32(hd.first[1]).u32(hd.count[1]);
  // MART: each artist's main sprites.
  std::stable_sort(by_artist.begin(), by_artist.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  per_artist.resize(order.size());
  for (const auto& w : by_artist) per_artist[w.first - 1u]++;
  works.u32(order.size());
  for (uint32_t n : per_artist) works.u32(n);
  for (const auto& w : by_artist) works.u32(w.second);
  Bytes maut;
  maut.u32(order.size());
  for (uint16_t id : order) {
    for (char c : names_[id - 1u])
      if (c) maut.u8(static_cast<uint8_t>(c));
    maut.u8(0);
  }
  report.sprites = static_cast<int>(entries.size());
  report.artists = static_cast<int>(order.size());
  report.bytes = static_cast<size_t>(dat_size_);
  PackPart blobs;
  blobs.scratch = scratch_;
  blobs.size = static_cast<uint32_t>(dat_size_);
  std::vector<PackPart> mdat;
  if (blobs.size) mdat.push_back(blobs);
  for (int alts = 0; alts < 2; ++alts) {
    Bytes b;
    b.u32(counts[alts]).u32(0).raw(rows[alts].b);
    out->add(alts ? "MALT" : "MIDX", std::move(b.b));
  }
  out->add("MHED", std::move(heads.b));
  out->add_parts("MDAT", std::move(mdat));
  out->add("MAUT", std::move(maut.b));
  out->add("MART", std::move(works.b));
  return true;
}

void SpriteExport::close_files() {
  for (std::FILE** f : {&scratch_, &journal_, &old_file_}) {
    if (*f) std::fclose(*f);
    *f = nullptr;
  }
}

}  // namespace pif::convert
