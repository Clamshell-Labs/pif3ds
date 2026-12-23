#include "convert/game_files.h"

#ifndef _WIN32
#include <dirent.h>
#include <sys/stat.h>
#endif
#include <sys/types.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "convert/fs.h"
#include "convert/limits.h"
#include "core/crc32.h"
#include "core/inflate.h"

static_assert(sizeof(off_t) >= 8, "zips over 2 GB need a 64-bit off_t");

namespace pif::convert {

std::string lower_path(const std::string& s) {
  std::string o(s);
  for (char& c : o) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (c == '\\') c = '/';
  }
  return o;
}

namespace {
uint16_t rd16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t rd32(const uint8_t* p) { return rd16(p) | (static_cast<uint32_t>(rd16(p + 2)) << 16); }
uint64_t rd64(const uint8_t* p) { return rd32(p) | (static_cast<uint64_t>(rd32(p + 4)) << 32); }

struct File {
  FILE* f = nullptr;
  explicit File(const std::string& p) : f(fs::open(p, "rb")) {}
  ~File() {
    if (f) std::fclose(f);
  }
  bool at(uint64_t off, void* dst, size_t n) const {
    return f && fseeko(f, static_cast<off_t>(off), SEEK_SET) == 0 && std::fread(dst, 1, n, f) == n;
  }
  uint64_t size() const {
    if (!f || fseeko(f, 0, SEEK_END) != 0) return 0;
    return static_cast<uint64_t>(ftello(f));
  }
};

const char* const kMarker = "data/mapinfos.rxdata";
}  // namespace

void GameFiles::put(Entry e) { entries_.push_back(std::move(e)); }

// Sort by lower-case path once per source; for duplicates the later source wins.
void GameFiles::finalize() {
  std::vector<std::pair<std::string, size_t>> order;
  order.reserve(entries_.size());
  for (size_t i = 0; i < entries_.size(); ++i) order.emplace_back(lower_path(entries_[i].rel), i);
  std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  std::vector<Entry> sorted;
  std::vector<std::string> keys;
  sorted.reserve(order.size());
  keys.reserve(order.size());
  for (size_t i = 0; i < order.size(); ++i) {
    if (i + 1 < order.size() && order[i + 1].first == order[i].first) continue;  // keep the last
    keys.push_back(std::move(order[i].first));
    sorted.push_back(std::move(entries_[order[i].second]));
  }
  entries_ = std::move(sorted);
  keys_ = std::move(keys);
}

const GameFiles::Entry* GameFiles::find(const std::string& rel) const {
  const std::string key = lower_path(rel);
  auto it = std::lower_bound(keys_.begin(), keys_.end(), key);
  if (it == keys_.end() || *it != key) return nullptr;
  return &entries_[static_cast<size_t>(it - keys_.begin())];
}

// Only the folders the converter reads; the rest of a game copy (.git, saves,
// the exe) is skipped, which also keeps the index small.
static bool wanted_top(const std::string& name) {
  const std::string l = lower_path(name);
  return l == "data" || l == "graphics" || l == "audio" || l == "fonts";
}

#ifdef _WIN32
void GameFiles::index_folder(int, const std::string&, const std::string&, int) {}  // fs::ops().list instead
#else
void GameFiles::index_folder(int src, const std::string& abs, const std::string& rel, int depth) {
  if (depth > kMaxFolderDepth || entries_.size() > kMaxGameEntries) return;
  DIR* d = opendir(abs.c_str());
  if (!d) return;
  std::vector<std::string> subdirs;
  while (dirent* e = readdir(d)) {
    const std::string name = e->d_name;
    if (name == "." || name == "..") continue;
    const std::string child_rel = rel.empty() ? name : rel + "/" + name;
    // The directory entry's type saves a stat per file: on the 3DS SD card
    // each stat is a filesystem request, and a game copy has ~30,000 files.
    // Sizes are read when a file is opened.
    bool dir;
    if (e->d_type == DT_DIR || e->d_type == DT_REG) {
      dir = e->d_type == DT_DIR;
    } else {
      struct stat st;
      if (stat((abs + "/" + name).c_str(), &st) != 0) continue;
      dir = S_ISDIR(st.st_mode);
    }
    if (dir) {
      if (rel.empty() && !wanted_top(name)) continue;
      subdirs.push_back(name);
    } else if (!rel.empty()) {
      Entry en;
      en.rel = child_rel;
      en.source = src;
      put(std::move(en));
    }
  }
  closedir(d);
  for (const std::string& s : subdirs) index_folder(src, abs + "/" + s, rel.empty() ? s : rel + "/" + s, depth + 1);
}
#endif

bool GameFiles::open_folder(const std::string& root) {
  const int src = static_cast<int>(sources_.size());
  sources_.push_back({root, false});
  if (fs::ops().list) {
    std::vector<std::string> names;
    if (!fs::ops().list(root.c_str(), &names)) {
      error_ = "can't list " + root;
      return false;
    }
    for (std::string& n : names) {
      const size_t slash = n.find('/');
      if (slash == std::string::npos || !wanted_top(n.substr(0, slash)) || entries_.size() > kMaxGameEntries) continue;
      Entry en;
      en.rel = std::move(n);
      en.source = src;
      put(std::move(en));
    }
  } else {
    index_folder(src, root, "", 0);
  }
  finalize();
  if (!find(kMarker)) {
    error_ = "no Data/MapInfos.rxdata in " + root;
    return false;
  }
  return true;
}

bool GameFiles::add_zip(const std::string& path) {
  File z(path);
  if (!z.f) {
    error_ = "can't open " + path;
    return false;
  }
  const uint64_t size = z.size();
  // End of central directory: within the last 64 KB + 22 bytes (the comment).
  const uint64_t tail = std::min<uint64_t>(size, 65557);
  std::vector<uint8_t> buf(static_cast<size_t>(tail));
  if (tail < 22 || !z.at(size - tail, buf.data(), buf.size())) {
    error_ = path + " is not a zip";
    return false;
  }
  long eocd = -1;
  for (long i = static_cast<long>(tail) - 22; i >= 0; --i)
    if (rd32(&buf[static_cast<size_t>(i)]) == 0x06054b50) {
      eocd = i;
      break;
    }
  if (eocd < 0) {
    error_ = path + " is not a zip (no end record)";
    return false;
  }
  const uint8_t* e = &buf[static_cast<size_t>(eocd)];
  uint64_t count = rd16(e + 10), cd_size = rd32(e + 12), cd_off = rd32(e + 16);
  if ((count == 0xFFFF || cd_off == 0xFFFFFFFFu) && eocd >= 20 &&
      rd32(&buf[static_cast<size_t>(eocd - 20)]) == 0x07064b50) {  // Zip64 locator
    uint8_t z64[56];
    if (!z.at(rd64(&buf[static_cast<size_t>(eocd - 20) + 8]), z64, sizeof z64) || rd32(z64) != 0x06064b50) {
      error_ = path + ": bad Zip64 record";
      return false;
    }
    count = rd64(z64 + 32);
    cd_size = rd64(z64 + 40);
    cd_off = rd64(z64 + 48);
  }
  // An entry is at least 46 bytes, so the count can't promise more than there is.
  if (cd_off > size || cd_size > size - cd_off || cd_size > kMaxZipIndex || count > cd_size / 46) {
    error_ = path + ": bad central directory";
    return false;
  }
  std::vector<uint8_t> cd(static_cast<size_t>(cd_size));
  if (!z.at(cd_off, cd.data(), cd.size())) {
    error_ = path + ": bad central directory";
    return false;
  }
  // First pass: names, to find the folder that holds Data/MapInfos.rxdata.
  struct Raw {
    std::string name;
    Entry en;
  };
  std::vector<Raw> raws;
  raws.reserve(static_cast<size_t>(count));
  size_t p = 0;
  for (uint64_t i = 0; i < count; ++i) {
    if (p + 46 > cd.size() || rd32(&cd[p]) != 0x02014b50) {
      error_ = path + ": bad central directory entry";
      return false;
    }
    const uint8_t* h = &cd[p];
    const uint16_t nlen = rd16(h + 28), xlen = rd16(h + 30), clen = rd16(h + 32);
    if (p + 46 + nlen + xlen + clen > cd.size()) {
      error_ = path + ": truncated central directory";
      return false;
    }
    Raw r;
    r.name.assign(reinterpret_cast<const char*>(h + 46), nlen);
    r.en.method = rd16(h + 10);
    r.en.crc = rd32(h + 16);
    r.en.csize = rd32(h + 20);
    r.en.usize = rd32(h + 24);
    r.en.offset = rd32(h + 42);
    // Zip64 extra field: the 0xFFFFFFFF fields, in order usize, csize, offset.
    for (size_t x = p + 46 + nlen; x + 4 <= p + 46 + nlen + xlen;) {
      const uint16_t id = rd16(&cd[x]), len = rd16(&cd[x + 2]);
      if (id == 0x0001) {
        size_t q = x + 4;
        if (r.en.usize == 0xFFFFFFFFu && q + 8 <= x + 4 + len) r.en.usize = rd64(&cd[q]), q += 8;
        if (r.en.csize == 0xFFFFFFFFu && q + 8 <= x + 4 + len) r.en.csize = rd64(&cd[q]), q += 8;
        if (r.en.offset == 0xFFFFFFFFu && q + 8 <= x + 4 + len) r.en.offset = rd64(&cd[q]);
      }
      x += 4u + len;
    }
    p += 46u + nlen + xlen + clen;
    // A name with a NUL isn't one the game could open.
    if (!r.name.empty() && r.name.back() != '/' && r.name.find('\0') == std::string::npos) raws.push_back(std::move(r));
  }
  // Prefix: "" if Data/ is at the root, else the folder holding it (≤ 2 deep).
  std::string prefix;
  bool found = false;
  for (const Raw& r : raws) {
    const std::string l = lower_path(r.name);
    if (l.size() >= std::strlen(kMarker) && l.compare(l.size() - std::strlen(kMarker), std::string::npos, kMarker) == 0) {
      const std::string pre = r.name.substr(0, r.name.size() - std::strlen(kMarker));
      if (std::count(pre.begin(), pre.end(), '/') <= 2 && (!found || pre.size() < prefix.size())) {
        prefix = pre;
        found = true;
      }
    }
  }
  // A graphics-only zip has no MapInfos: then take the folder holding Graphics/.
  if (!found) {
    for (const Raw& r : raws) {
      const std::string l = lower_path(r.name);
      const size_t g = l.find("graphics/");
      if (g != std::string::npos && (g == 0 || l[g - 1] == '/') && std::count(l.begin(), l.begin() + static_cast<long>(g), '/') <= 2) {
        prefix = r.name.substr(0, g);
        found = true;
        break;
      }
    }
  }
  if (!found) {
    error_ = path + " has no Infinite Fusion files (Data/ or Graphics/)";
    return false;
  }
  const int src = static_cast<int>(sources_.size());
  sources_.push_back({path, true});
  for (Raw& r : raws) {
    if (r.name.compare(0, prefix.size(), prefix) != 0) continue;
    std::string rel = r.name.substr(prefix.size());
    const size_t slash = rel.find('/');
    if (slash == std::string::npos || !wanted_top(rel.substr(0, slash))) continue;
    r.en.rel = std::move(rel);
    r.en.source = src;
    put(std::move(r.en));
  }
  finalize();
  return true;
}

bool GameFiles::exists(const std::string& rel) const { return find(rel) != nullptr; }

bool GameFiles::read(const std::string& rel, std::vector<uint8_t>& out) const {
  const Entry* e = find(rel);
  if (!e) return false;
  const Source& s = sources_[static_cast<size_t>(e->source)];
  if (!s.zip) {
    File f(s.path + "/" + e->rel);
    if (!f.f) return false;
    const uint64_t n = f.size();
    if (n > kMaxGameFile) return false;
    out.resize(static_cast<size_t>(n));
    return out.empty() || f.at(0, out.data(), out.size());
  }
  File z(s.path);
  // Sizes come from the zip: check them against the file before making room.
  const uint64_t zsize = z.size();
  if (e->usize > kMaxGameFile || e->csize > zsize || e->offset > zsize) return false;
  if (e->method == 8 && e->usize > (e->csize + 1) * 1032) return false;  // more than deflate can pack
  uint8_t lh[30];
  if (!z.at(e->offset, lh, sizeof lh) || rd32(lh) != 0x04034b50) return false;
  const uint64_t data = e->offset + 30 + rd16(lh + 26) + rd16(lh + 28);
  if (e->method == 0 && e->csize != e->usize) return false;
  out.resize(static_cast<size_t>(e->usize));
  if (e->method == 0) {
    if (!out.empty() && !z.at(data, out.data(), out.size())) return false;
  } else if (e->method == 8) {
    std::vector<uint8_t> comp(static_cast<size_t>(e->csize));
    if (!comp.empty() && !z.at(data, comp.data(), comp.size())) return false;
    // Room for one extra byte catches members larger than they claim.
    std::vector<uint8_t> tmp(out.size() + 1);
    const long n = raw_inflate(comp.data(), comp.size(), tmp.data(), tmp.size());
    if (n != static_cast<long>(out.size())) return false;
    std::memcpy(out.data(), tmp.data(), out.size());
  } else {
    return false;  // other compressors (deflate64, LZMA…) aren't supported
  }
  return crc32(out.data(), out.size()) == e->crc;
}

std::vector<std::string> GameFiles::list(const std::string& dir) const {
  std::vector<std::string> out;
  const std::string pre = lower_path(dir) + "/";
  auto it = std::lower_bound(keys_.begin(), keys_.end(), pre);
  for (; it != keys_.end() && it->compare(0, pre.size(), pre) == 0; ++it)
    if (it->find('/', pre.size()) == std::string::npos) out.push_back(entries_[static_cast<size_t>(it - keys_.begin())].rel);
  return out;
}

std::vector<std::string> GameFiles::list_recursive(const std::string& dir) const {
  std::vector<std::string> out;
  const std::string pre = lower_path(dir) + "/";
  auto it = std::lower_bound(keys_.begin(), keys_.end(), pre);
  for (; it != keys_.end() && it->compare(0, pre.size(), pre) == 0; ++it)
    out.push_back(entries_[static_cast<size_t>(it - keys_.begin())].rel);
  return out;
}

}  // namespace pif::convert
