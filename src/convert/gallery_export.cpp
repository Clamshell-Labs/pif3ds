// GALR: who drew how many sprites, for Goldenrod's art gallery, and for its
// upper floor how complete each species is (SpriteCreditsUtils.rb). Twin of
// tools/exporter/lib/pif/gallery_export.rb.
#include <algorithm>
#include <cctype>

#include "convert/mon_export.h"

namespace pif::convert {

namespace {
constexpr size_t kTop = 5, kLine = 10;
constexpr int kMinSprites = 6;  // fewer can't fill the gallery

struct Tally {
  uint32_t artist;
  int count;
};

bool digit(char c) { return c >= '0' && c <= '9'; }

// "25", "1.4", "1.4a": head, body (0 = unfused) and the variant's letters.
bool sprite_name(const std::string& s, uint32_t* head, uint32_t* body, uint32_t* letters) {
  size_t i = 0;
  auto number = [&](uint32_t* out) {
    const size_t start = i;
    uint32_t v = 0;
    while (i < s.size() && digit(s[i]) && i - start < 4) v = v * 10 + static_cast<uint32_t>(s[i++] - '0');
    *out = v;
    return i > start && !(i < s.size() && digit(s[i]));
  };
  if (!number(head)) return false;
  *body = 0;
  if (i < s.size() && s[i] == '.') {
    ++i;
    if (!number(body)) return false;
  }
  *letters = 0;
  if (s.size() - i > 3) return false;
  for (; i < s.size(); ++i) {
    if (!std::isalpha(static_cast<unsigned char>(s[i]))) return false;
    *letters = *letters << 8 | static_cast<uint8_t>(s[i]);
  }
  return true;
}
}  // namespace

std::vector<uint8_t> MonExport::gallery_record() {
  struct Sprite {
    uint64_t key;  // head, body, letters
    uint32_t artist;
  };
  std::vector<Sprite> sprites;
  std::vector<std::string> names;
  std::map<std::string, uint32_t> ids;
  {
    const std::string text = game_.read_text(game_.sprite_credits_path());
    for (size_t p = 0; p < text.size();) {
      size_t e = text.find('\n', p);
      if (e == std::string::npos) e = text.size();
      const std::string line = scrub_utf8(text.substr(p, e - p));
      p = e + 1;
      const size_t c1 = line.find(',');
      if (c1 == std::string::npos) continue;
      const size_t c2 = line.find(',', c1 + 1);
      const std::string artist = credit_name(line.substr(c1 + 1, c2 == std::string::npos ? c2 : c2 - c1 - 1));
      uint32_t head = 0, body = 0, letters = 0;
      if (artist.empty() || !sprite_name(line.substr(0, c1), &head, &body, &letters)) continue;
      if (head < 1 || head > nb_pokemon_ || body > nb_pokemon_) continue;
      const auto it = ids.emplace(artist, static_cast<uint32_t>(names.size()));
      if (it.second) names.push_back(artist);
      sprites.push_back({static_cast<uint64_t>(head) << 40 | static_cast<uint64_t>(body) << 24 | letters, it.first->second});
    }
  }
  if (sprites.empty()) return {};
  // A sprite listed twice belongs to the last artist named.
  std::stable_sort(sprites.begin(), sprites.end(), [](const Sprite& a, const Sprite& b) { return a.key < b.key; });
  size_t kept = 0;
  for (size_t i = 0; i < sprites.size(); ++i)
    if (i + 1 == sprites.size() || sprites[i + 1].key != sprites[i].key) sprites[kept++] = sprites[i];
  sprites.resize(kept);

  std::vector<int> per_artist(names.size()), unique(static_cast<size_t>(nb_pokemon_) + 1);
  std::vector<uint64_t> pairs;  // artist << 16 | species, one per sprite and part
  pairs.reserve(sprites.size() * 2);
  uint32_t drawn = 0;
  for (const Sprite& s : sprites) {
    const uint32_t head = static_cast<uint32_t>(s.key >> 40), body = static_cast<uint32_t>(s.key >> 24) & 0xFFFF;
    const bool main = (s.key & 0xFFFFFF) == 0;
    ++per_artist[s.artist];
    drawn += main;
    pairs.push_back(static_cast<uint64_t>(s.artist) << 16 | head);
    if (body && body != head) pairs.push_back(static_cast<uint64_t>(s.artist) << 16 | body);
    if (!body || !main) continue;
    ++unique[head];
    if (body != head) ++unique[body];
  }
  std::sort(pairs.begin(), pairs.end());
  const auto better = [&](const Tally& a, const Tally& b) {
    return a.count != b.count ? a.count > b.count : names[a.artist] < names[b.artist];
  };
  struct Favourite {
    uint32_t species = 0;
    int count = 0;
  };
  std::vector<Favourite> favourite(names.size());
  std::vector<std::vector<Tally>> by_species(static_cast<size_t>(nb_pokemon_) + 1);
  for (size_t i = 0; i < pairs.size();) {
    size_t j = i;
    while (j < pairs.size() && pairs[j] == pairs[i]) ++j;
    const uint32_t artist = static_cast<uint32_t>(pairs[i] >> 16), species = static_cast<uint32_t>(pairs[i] & 0xFFFF);
    const int n = static_cast<int>(j - i);
    if (n > favourite[artist].count) favourite[artist] = {species, n};
    by_species[species].push_back({artist, n});
    i = j;
  }

  std::vector<Tally> artists;
  for (uint32_t i = 0; i < names.size(); ++i)
    if (per_artist[i] >= kMinSprites) artists.push_back({i, per_artist[i]});
  std::sort(artists.begin(), artists.end(), better);

  // Trainer Card flags: a species and its whole evolution line (get_related_species).
  struct Flag {
    std::string name;
    std::vector<int64_t> line;
  };
  std::vector<Flag> flags;
  for (const std::string& path : game_.files().list("Graphics/Pictures/Trainer Card/backgrounds/flags")) {
    const std::string file = path.substr(path.rfind('/') + 1), end = "_FLAG.png";
    if (file.size() <= end.size() || file.compare(file.size() - end.size(), end.size(), end) != 0) continue;
    auto it = species_by_sym_.find(file.substr(0, file.size() - end.size()));
    if (it == species_by_sym_.end()) continue;
    const Node* first = it->second;
    for (int depth = 0; depth < 5; ++depth) {
      const Node* before = nullptr;
      for (int ev : sp(*first, "evolutions").items)
        if (truthy(spm_->item(spm_->at(ev), 3)) && !before) {
          auto b = species_by_sym_.find(spm_->item(spm_->at(ev), 0).s);
          if (b != species_by_sym_.end()) before = b->second;
        }
      if (!before) break;
      first = before;
    }
    Flag f{sp(*it->second, "real_name").s, {to_i(sp(*first, "id_number"))}};
    for (size_t i = 0; i < f.line.size(); ++i) {
      const auto s = species_by_number_.find(f.line[i]);
      if (s == species_by_number_.end()) continue;
      for (int ev : sp(*s->second, "evolutions").items) {
        const MNode& a = spm_->at(ev);
        const int64_t n = species_number(spm_->item(a, 0).s);
        if (!truthy(spm_->item(a, 3)) && n > 0 && n <= nb_pokemon_ && f.line.size() < kLine &&
            std::find(f.line.begin(), f.line.end(), n) == f.line.end())
          f.line.push_back(n);
      }
    }
    flags.push_back(std::move(f));
  }
  // by_species below has room for the game's species only.
  for (Flag& f : flags)
    f.line.erase(std::remove_if(f.line.begin(), f.line.end(), [&](int64_t n) { return n < 0 || n > nb_pokemon_; }), f.line.end());
  std::sort(flags.begin(), flags.end(), [](const Flag& a, const Flag& b) { return a.name < b.name; });

  StringTable strings(12 + 16 * artists.size() + 40 * static_cast<size_t>(nb_pokemon_) + 56 * flags.size());
  Bytes out;
  auto top = [&](std::vector<Tally> t) {
    std::sort(t.begin(), t.end(), better);
    t.resize(std::min(t.size(), kTop));
    for (size_t i = 0; i < kTop; ++i) out.u32(i < t.size() ? strings.add(names[t[i].artist]) : 0);
    for (size_t i = 0; i < kTop; ++i) out.u16(i < t.size() ? t[i].count : 0);
  };
  auto species_name = [&](int64_t n) {
    const auto s = species_by_number_.find(n);
    return s == species_by_number_.end() ? std::string("???") : sp(*s->second, "real_name").s;
  };
  out.u16(static_cast<int64_t>(artists.size())).u16(nb_pokemon_).u16(static_cast<int64_t>(flags.size())).u16(0).u32(drawn);
  for (const Tally& a : artists) {
    const Favourite& f = favourite[a.artist];
    out.u32(strings.add(names[a.artist])).u32(strings.add(species_name(f.species)));
    out.u16(a.count).u16(f.species).u16(f.count).u16(0);
  }
  for (int64_t n = 1; n <= nb_pokemon_; ++n) {
    out.u32(strings.add(species_name(n))).u16(unique[static_cast<size_t>(n)]).u16(0);
    top(by_species[static_cast<size_t>(n)]);
    out.u16(0);
  }
  for (const Flag& f : flags) {
    std::map<uint32_t, int> sum;
    for (int64_t n : f.line)
      for (const Tally& t : by_species[static_cast<size_t>(n)]) sum[t.artist] += t.count;
    std::vector<Tally> t;
    for (const auto& kv : sum) t.push_back({kv.first, kv.second});
    out.u32(strings.add(f.name));
    for (size_t i = 0; i < kLine; ++i) out.u16(i < f.line.size() ? f.line[i] : 0);
    top(std::move(t));
    out.u16(0);
  }
  out.raw(strings.bytes());
  return out.b;
}

}  // namespace pif::convert
