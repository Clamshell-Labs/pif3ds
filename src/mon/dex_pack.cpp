#include "mon/dex_pack.h"

#include <algorithm>
#include <cctype>
#include <cstring>

#include "core/bytes.h"
#include "core/pack.h"

namespace pif::mon {

namespace {
constexpr uint32_t kRow = 12, kStep = 128;

bool same_letter(char a, char b) {
  return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
}

// gsub(/from/i, to)
void replace_all(std::string* s, const std::string& from, const std::string& to) {
  if (from.empty()) return;
  for (auto at = s->begin();;) {
    at = std::search(at, s->end(), from.begin(), from.end(), same_letter);
    if (at == s->end()) return;
    const auto pos = at - s->begin();
    s->replace(static_cast<size_t>(pos), from.size(), to);
    at = s->begin() + pos + static_cast<std::ptrdiff_t>(to.size());
  }
}
}  // namespace

std::string split_and_combine(const std::string& a, const std::string& b, char sep) {
  const size_t p = b.find(sep);
  std::string out = a.substr(0, a.find(sep));
  out += sep;
  if (sep != ' ') out += ' ';
  const std::string rest = p != std::string::npos && p + 1 < b.size() ? b.substr(p + 1) : b.substr(0, p);
  return out + rest.substr(std::min(rest.find_first_not_of(' '), rest.size()));  // the game leaves two spaces
}

bool DexPack::read_at(uint32_t off, void* dst, size_t size) const {
  return file_ && std::fseek(file_, static_cast<long>(off), SEEK_SET) == 0 && std::fread(dst, 1, size, file_) == size;
}

void DexPack::close() {
  if (file_) std::fclose(file_);
  file_ = nullptr;
  heads_.clear();
}

bool DexPack::open(const char* path) {
  close();
  file_ = std::fopen(path, "rb");
  uint8_t h[32];
  if (!read_at(0, h, sizeof h) || std::memcmp(h, "PIFK", 4) != 0 || rd16(h + 4) != PackView::kVersion ||
      rd16(h + 6) != static_cast<uint16_t>(PackKind::Dex)) {
    close();
    return false;
  }
  const uint32_t count = rd32(h + 8), toc = rd32(h + 12);
  uint32_t heads_off = 0, heads_size = 0, index_size = 0;
  index_off_ = text_off_ = text_size_ = rows_ = 0;
  for (uint32_t i = 0; i < count && i < 16; ++i) {
    uint8_t e[16];
    if (!read_at(toc + i * 16, e, sizeof e)) break;
    const uint32_t off = rd32(e + 4), size = rd32(e + 8);
    switch (rd32(e)) {
      case fourcc("DHED"): heads_off = off, heads_size = size; break;
      case fourcc("DIDX"): index_off_ = off, index_size = size; break;
      case fourcc("DTXT"): text_off_ = off, text_size_ = size; break;
      default: break;
    }
  }
  std::vector<uint8_t> b(heads_size < 1024 * 1024 ? heads_size : 0);
  if (b.size() < 4 || !index_off_ || !text_off_ || !read_at(heads_off, b.data(), b.size())) {
    close();
    return false;
  }
  rows_ = rd32(b.data());
  const uint32_t n = static_cast<uint32_t>(b.size() / 4 - 1);
  if (rows_ > index_size / kRow || n != (rows_ + kStep - 1) / kStep) {
    close();
    return false;
  }
  heads_.resize(n);
  for (uint32_t i = 0; i < n; ++i) heads_[i] = rd32(b.data() + 4 + 4 * i);
  return true;
}

bool DexPack::find(uint32_t key, std::vector<Row>* out) const {
  out->clear();
  // The last block that starts before the key: its rows may begin there.
  const auto it = std::lower_bound(heads_.begin(), heads_.end(), key);
  uint32_t block = static_cast<uint32_t>(it - heads_.begin());
  if (block > 0) --block;
  uint8_t b[kStep * kRow];
  for (; block < heads_.size() && heads_[block] <= key; ++block) {
    const uint32_t first = block * kStep, n = std::min(kStep, rows_ - first);
    if (!read_at(index_off_ + first * kRow, b, n * kRow)) return false;
    for (uint32_t i = 0; i < n; ++i) {
      const uint8_t* r = b + i * kRow;
      const uint32_t k = rd32(r), off = rd32(r + 4);
      const uint16_t size = rd16(r + 8);
      if (k > key) return !out->empty();
      if (k == key && off <= text_size_ && size <= text_size_ - off) out->push_back({off, size, r[10]});
    }
  }
  return !out->empty();
}

bool DexPack::strings(const Row& r, std::vector<std::string>* out) const {
  out->clear();
  std::string b(r.size, '\0');
  if (r.size == 0 || !read_at(text_off_ + r.offset, &b[0], b.size())) return false;
  for (size_t p = 0; p < b.size();) {
    const size_t e = std::min(b.find('\0', p), b.size());
    out->push_back(b.substr(p, e - p));
    p = e + 1;
  }
  return true;
}

bool DexPack::text(const Species& s, uint8_t pick, const uint8_t* drawings, int drawings_n, int which, Rng& rng,
                   DexText* out) const {
  *out = DexText{};
  if (!file_) return false;
  std::vector<Row> rows;
  std::vector<std::string> body, head;
  if (!find(s.body, &rows) || !strings(rows[0], &body) || body.size() < 2) return false;
  if (!s.fused()) {
    out->category = body[0];
    out->entry = body[1];
    out->author = "Game Freak";
    return true;
  }
  if (!find(s.head, &rows) || !strings(rows[0], &head) || head.size() < 2) return false;
  out->category = split_and_combine(body[0], head[0], ' ');

  find(static_cast<uint32_t>(s.head) << 16 | s.body, &rows);
  rows.erase(std::remove_if(rows.begin(), rows.end(),
                            [&](const Row& r) {
                              if (pick) return r.pick != pick;
                              return std::find(drawings, drawings + drawings_n, r.pick) != drawings + drawings_n;
                            }),
             rows.end());
  std::vector<std::string> own;
  if (!rows.empty()) {
    out->count = static_cast<int>(rows.size());
    out->index = (which % out->count + out->count) % out->count;
    if (strings(rows[static_cast<size_t>(out->index)], &own) && own.size() >= 2) {
      out->entry = own[0];
      replace_all(&out->entry, "POKENAME", s.name);
      out->author = own[1];
      return true;
    }
  }
  auto line = [&](const std::vector<std::string>& of, const char* name) {
    std::string t = of.size() > 2 ? of[2 + static_cast<size_t>(rng.below(static_cast<int>(of.size()) - 2))] : of[1];
    replace_all(&t, name, s.name);
    return t;
  };
  out->generated = true;
  out->count = 1;
  out->index = 0;
  const std::string a = line(body, s.body_data.name);
  out->entry = split_and_combine(a, line(head, s.head_data.name), '.');
  if (out->entry.empty() || out->entry.back() != '.') out->entry += '.';
  out->author = "Auto-generated";
  return true;
}

}  // namespace pif::mon
