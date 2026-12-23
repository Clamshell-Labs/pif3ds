// EGGS and EGGI: what the Day Care and hatching need of each species in scope,
// and the egg pictures. Twin of tools/exporter/lib/pif/egg_export.rb.
#include <algorithm>

#include "convert/mon_export.h"
#include "convert/png.h"
#include "convert/sprite_export.h"

namespace pif::convert {

namespace {
constexpr const char* kGroups[] = {"Monster", "Water1", "Bug",    "Flying",    "Field", "Fairy", "Grass",       "Humanlike",
                                   "Water3",  "Mineral", "Amorphous", "Water2", "Ditto", "Dragon", "Undiscovered"};
constexpr int kEggPx = 80, kSprite = 96;
constexpr int kCracks = 1000, kTripleEgg = 1005;
}  // namespace

std::vector<uint8_t> MonExport::egg_record() {
  std::vector<uint8_t> moves;
  auto u16_to = [](std::vector<uint8_t>* v, int64_t n) {
    v->push_back(static_cast<uint8_t>(n));
    v->push_back(static_cast<uint8_t>(n >> 8));
  };
  Bytes out;
  out.u16(static_cast<int64_t>(scope_.size())).u16(0);
  const size_t base = 4 + 20 * scope_.size();
  for (int n : scope_) {
    const MNode& s = *species_by_number_[n];
    int64_t groups = 0;
    const MNode& gr = sp(s, "egg_groups");
    auto mark = [&](const std::string& name) {
      for (size_t k = 0; k < std::size(kGroups); ++k)
        if (name == kGroups[k]) groups |= int64_t{1} << k;
    };
    if (gr.type == MType::Symbol) mark(gr.s);
    for (int g : gr.items) mark(spm_->at(g).s);
    // get_baby_species, as far back as the species in scope go. A step that
    // needs an incense (Chingling) is taken only by a parent that holds it.
    int64_t baby = n, plain = n;
    std::string incense;
    for (int depth = 0; depth < 5; ++depth) {
      int64_t before = -1;
      for (int ev : sp(*species_by_number_[baby], "evolutions").items) {
        const MNode& a = spm_->at(ev);
        if (!truthy(spm_->item(a, 3))) continue;
        before = species_number(spm_->item(a, 0).s);
        break;
      }
      if (std::find(scope_.begin(), scope_.end(), before) == scope_.end()) break;
      baby = before;
      const MNode& need = sp(*species_by_number_[baby], "incense");
      if (need.type == MType::Symbol) incense = need.s;
      if (incense.empty()) plain = baby;
    }
    const size_t at = moves.size();
    int64_t count = 0;
    for (int mv : sp(s, "egg_moves").items) {
      const auto it = move_index_.find(spm_->at(mv).s);
      if (it == move_index_.end()) continue;
      u16_to(&moves, it->second);
      ++count;
    }
    out.u16(to_i(sp(s, "hatch_steps"))).u16(groups).u16(pack_species(baby)).u16(pack_species(plain));
    out.u32(incense.empty() ? 0 : sym_hash(incense)).u32(static_cast<int64_t>(base + at)).u16(count).u16(0);
  }
  out.raw(moves);
  return out.b;
}

std::vector<uint8_t> MonExport::egg_art_record() {
  struct Art {
    int id;
    std::vector<uint8_t> blob;
  };
  std::vector<Art> arts;
  // A picture at 2x: every other pixel, standing on the bottom of a battler's square.
  auto add = [&](int id, const Image& img, int x0) {
    if (x0 + kEggPx * 2 > img.w || kEggPx * 2 > img.h) return;
    std::vector<uint8_t> px(static_cast<size_t>(kSprite) * kSprite * 4);
    for (int y = 0; y < kEggPx; ++y)
      for (int x = 0; x < kEggPx; ++x)
        std::copy_n(img.rgba.data() + (static_cast<size_t>(y) * 2 * img.w + x0 + x * 2) * 4, 4,
                    px.data() + (static_cast<size_t>(y + kSprite - kEggPx) * kSprite + x + (kSprite - kEggPx) / 2) * 4);
    uint8_t colours = 0;
    Art a{id, {}};
    if (SpriteExport::encode(px, &colours, &a.blob)) arts.push_back(std::move(a));
  };
  auto load = [&](const std::string& name, Image* img) {
    std::vector<uint8_t> buf;
    std::string err;
    return game_.files().read("Graphics/Battlers/Eggs/" + name + ".png", buf) && decode_png(buf.data(), buf.size(), img, &err);
  };
  Image img;
  if (load("000", &img)) add(0, img, 0);
  for (int n : scope_)
    if (n < kCracks && load(std::to_string(n), &img)) add(n, img, 0);
  if (load("000_cracks", &img))
    for (int i = 0; i < 5; ++i) add(kCracks + i, img, i * kEggPx * 2);
  if (load("egg_base", &img)) add(kTripleEgg, img, 0);
  if (arts.empty()) return {};
  Bytes out;
  out.u16(static_cast<int64_t>(arts.size())).u16(0);
  size_t at = 4 + 12 * arts.size();
  for (const Art& a : arts) {
    out.u16(a.id).u16(0).u32(static_cast<int64_t>(at)).u32(static_cast<int64_t>(a.blob.size()));
    at += a.blob.size();
  }
  for (const Art& a : arts) out.raw(a.blob);
  return out.b;
}

}  // namespace pif::convert
