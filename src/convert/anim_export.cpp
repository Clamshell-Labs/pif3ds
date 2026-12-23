#include "convert/anim_export.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <functional>

#include "convert/audio_export.h"
#include "convert/bytecode.h"
#include "convert/map_export.h"
#include "core/symbol.h"

namespace pif::convert {

namespace {
// The ones the maps' events and the engine show (AnimExport::IDS).
constexpr int kIds[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 24, 25, 26, 31};
constexpr int kCount = 32;

struct Timing {
  int64_t frame, volume, pitch;
  std::string name;
};

void each(Game& game, const std::function<void(int, const Marshal&, const MNode&)>& f) {
  if (!game.exists("Data/Animations.rxdata")) return;
  const Marshal* m = game.load("Animations.rxdata");
  if (!m) return;
  for (int id : kIds) {
    const MNode& a = m->item(m->root(), static_cast<size_t>(id));
    if (a.type != MType::Nil) f(id, *m, a);
  }
}

std::vector<Timing> timings(const Marshal& m, const MNode& anim) {
  std::vector<Timing> out;
  for (int k : m.ivar(anim, "timings").items) {
    const MNode& t = m.at(k);
    const MNode& se = m.ivar(t, "se");
    const std::string name = to_s(m, m.ivar(se, "name"));
    if (!name.empty()) out.push_back({to_i(m.ivar(t, "frame")), to_i(m.ivar(se, "volume")), to_i(m.ivar(se, "pitch")), name});
  }
  return out;
}

// "[n]" at the end of the name: frames a second.
int speed(const std::string& name) {
  size_t end = name.size();
  auto space = [&](size_t i) { return std::isspace(static_cast<unsigned char>(name[i])) != 0; };
  while (end > 0 && space(end - 1)) --end;
  if (end == 0 || name[end - 1] != ']') return 20;
  --end;
  while (end > 0 && space(end - 1)) --end;
  size_t at = end;
  while (at > 0 && std::isdigit(static_cast<unsigned char>(name[at - 1]))) --at;
  if (at == end) return 20;
  const int n = std::atoi(name.substr(at, end - at).c_str());
  while (at > 0 && space(at - 1)) --at;
  return at > 0 && name[at - 1] == '[' ? n : 20;
}

void animation(const Marshal& m, const MNode& a, Bytes* out) {
  const auto& frames = m.ivar(a, "frames").items;
  const size_t n = std::min(frames.size(), static_cast<size_t>(clamp(to_i(m.ivar(a, "frame_max")), 0, 0xFF)));
  std::vector<int64_t> starts = {0};
  Bytes cells;
  for (size_t i = 0; i < n; ++i) {
    const MNode& f = m.at(frames[i]);
    Table d;
    d.load(m.ivar(f, "cell_data"));
    int64_t count = 0;
    for (int c = 0, max = static_cast<int>(clamp(to_i(m.ivar(f, "cell_max")), 0, d.xsize)); c < max; ++c) {
      int16_t v[8] = {-1};
      for (int k = 0; k < 8; ++k)
        if (const int16_t* p = d.at(static_cast<size_t>(c) + static_cast<size_t>(k) * static_cast<size_t>(d.xsize))) v[k] = *p;
      if (v[0] < 0) continue;
      cells.u8(v[0]).u8(v[6]).u8(v[7]).u8(v[5]).u16(v[1]).u16(v[2]).u16(v[3]).u16(v[4]);
      ++count;
    }
    starts.push_back(starts.back() + count);
  }
  const std::vector<Timing> sounds = timings(m, a);
  out->u32(symbol_hash(("Animations/" + to_s(m, m.ivar(a, "animation_name"))).c_str()));
  out->u16(to_i(m.ivar(a, "animation_hue"))).u8(to_i(m.ivar(a, "position"))).u8(speed(to_s(m, m.ivar(a, "name"))));
  out->u8(static_cast<int64_t>(n)).u8(static_cast<int64_t>(sounds.size())).u16(0);
  for (const Timing& t : sounds) out->u8(t.frame).u8(t.volume).u8(t.pitch).u8(0).u32(AudioExport::key("se", t.name));
  for (int64_t s : starts) out->u16(s);
  if (starts.size() % 2) out->u16(0);
  out->raw(cells.b);
}
}  // namespace

std::vector<uint8_t> anim_record(Game& game) {
  Bytes index, body;
  int64_t offsets[kCount] = {};
  each(game, [&](int id, const Marshal& m, const MNode& a) {
    offsets[id] = static_cast<int64_t>(4 + 4 * kCount + body.size());
    animation(m, a, &body);
  });
  index.u16(kCount).u16(0);
  for (int64_t o : offsets) index.u32(o);
  index.raw(body.b);
  return std::move(index.b);
}

std::vector<std::string> anim_sheets(Game& game) {
  std::vector<std::string> names;
  each(game, [&](int, const Marshal& m, const MNode& a) {
    const std::string n = to_s(m, m.ivar(a, "animation_name"));
    if (!n.empty() && std::find(names.begin(), names.end(), n) == names.end()) names.push_back(n);
  });
  return names;
}

std::vector<std::string> anim_sounds(Game& game) {
  std::vector<std::string> names;
  each(game, [&](int, const Marshal& m, const MNode& a) {
    for (const Timing& t : timings(m, a))
      if (std::find(names.begin(), names.end(), t.name) == names.end()) names.push_back(t.name);
  });
  return names;
}

}  // namespace pif::convert
