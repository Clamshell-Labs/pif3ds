#include "convert/audio_export.h"

#include <algorithm>
#include <cstring>

#include "audio/decoder.h"
#include "convert/anim_export.h"
#include "convert/battle_export.h"
#include "core/symbol.h"

namespace pif::convert {

namespace {

const char* dir_of(const std::string& cat) {
  if (cat == "bgm") return "Audio/BGM";
  if (cat == "me") return "Audio/ME";
  if (cat == "se") return "Audio/SE";
  if (cat == "bgs") return "Audio/BGS";
  if (cat == "steps") return "Audio/SE/steps";
  if (cat == "anim") return "Audio/SE/Anim";
  return "Audio/SE/Cries";
}

int cat_id(const std::string& cat) { return cat == "bgm" ? 0 : cat == "me" ? 1 : cat == "se" || cat == "anim" ? 2 : cat == "bgs" ? 4 : 3; }

std::string lower_ascii(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return s;
}

// File.basename(name.tr("\\", "/")) without a sound extension.
std::string base_name(const std::string& name) {
  std::string s = name;
  std::replace(s.begin(), s.end(), '\\', '/');
  while (s.size() > 1 && s.back() == '/') s.pop_back();
  const size_t slash = s.rfind('/');
  if (slash != std::string::npos && s.size() > 1) s = s.substr(slash + 1);
  const size_t dot = s.rfind('.');
  if (dot != std::string::npos) {
    const std::string ext = lower_ascii(s.substr(dot + 1));
    for (const char* e : {"ogg", "mp3", "wav", "mid", "midi", "wma"})
      if (ext == e) return s.substr(0, dot);
  }
  return s;
}

bool is_word(unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c >= 0x80; }
bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r'; }

void put_utf8(std::string& o, uint32_t cp) {
  if (cp < 0x80) {
    o += static_cast<char>(cp);
  } else if (cp < 0x800) {
    o += static_cast<char>(0xC0 | cp >> 6);
    o += static_cast<char>(0x80 | (cp & 0x3F));
  } else {
    o += static_cast<char>(0xE0 | cp >> 12);
    o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    o += static_cast<char>(0x80 | (cp & 0x3F));
  }
}

// Latin-1 letter + combining mark (U+0300 grave, 0301 acute, 0302 circumflex,
// 0303 tilde, 0308 diaeresis) => precomposed, or 0.
uint32_t compose(uint32_t base, uint32_t mark) {
  static const struct { char b; uint16_t marks[5]; } kTable[] = {
      {'A', {0xC0, 0xC1, 0xC2, 0xC3, 0xC4}}, {'E', {0xC8, 0xC9, 0xCA, 0, 0xCB}}, {'I', {0xCC, 0xCD, 0xCE, 0, 0xCF}},
      {'O', {0xD2, 0xD3, 0xD4, 0xD5, 0xD6}}, {'U', {0xD9, 0xDA, 0xDB, 0, 0xDC}}, {'N', {0, 0, 0, 0xD1, 0}},
      {'a', {0xE0, 0xE1, 0xE2, 0xE3, 0xE4}}, {'e', {0xE8, 0xE9, 0xEA, 0, 0xEB}}, {'i', {0xEC, 0xED, 0xEE, 0, 0xEF}},
      {'o', {0xF2, 0xF3, 0xF4, 0xF5, 0xF6}}, {'u', {0xF9, 0xFA, 0xFB, 0, 0xFC}}, {'n', {0, 0, 0, 0xF1, 0}},
      {'y', {0, 0xFD, 0, 0, 0xFF}}, {'Y', {0, 0xDD, 0, 0, 0}},
  };
  int m = mark == 0x300 ? 0 : mark == 0x301 ? 1 : mark == 0x302 ? 2 : mark == 0x303 ? 3 : mark == 0x308 ? 4 : -1;
  if (m < 0) return 0;
  for (const auto& e : kTable)
    if (static_cast<uint32_t>(e.b) == base) return e.marks[m];
  return 0;
}

}  // namespace

uint32_t AudioExport::key(const std::string& cat, const std::string& name) {
  return pif::symbol_hash((cat + "/" + lower_ascii(base_name(name))).c_str());
}

std::string AudioExport::norm(const std::string& in) {
  const std::string s = scrub_utf8(in);
  std::vector<uint32_t> cps;
  for (size_t i = 0; i < s.size();) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    uint32_t cp;
    int n;
    if (c < 0x80) cp = c, n = 1;
    else if (c < 0xE0) cp = c & 0x1F, n = 2;
    else if (c < 0xF0) cp = c & 0x0F, n = 3;
    else cp = c & 0x07, n = 4;
    for (int k = 1; k < n && i + k < s.size(); ++k) cp = cp << 6 | (static_cast<unsigned char>(s[i + k]) & 0x3F);
    i += static_cast<size_t>(n);
    if (!cps.empty())
      if (uint32_t p = compose(cps.back(), cp)) {
        cps.back() = p;
        continue;
      }
    cps.push_back(cp);
  }
  std::string o;
  for (uint32_t cp : cps) {
    if (cp >= 'A' && cp <= 'Z') cp += 32;
    else if (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) cp += 32;
    if (cp >= 0x10000) {  // outside the BMP: copy as is
      o += static_cast<char>(0xF0 | cp >> 18);
      o += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
      o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      o += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
      put_utf8(o, cp);
    }
  }
  return o;
}

const std::map<std::string, std::string>& AudioExport::dir_index(const std::string& cat) {
  auto it = dirs_.find(cat);
  if (it != dirs_.end()) return it->second;
  std::map<std::string, std::string>& idx = dirs_[cat];
  // GameFiles lists by lower-cased path, as the exporter sorts Dir.children.
  for (const std::string& rel : game_.files().list(dir_of(cat))) {
    const std::string file = rel.substr(rel.rfind('/') + 1);
    const size_t dot = file.rfind('.');
    if (dot == std::string::npos || dot == 0) continue;
    const std::string ext = lower_ascii(file.substr(dot));
    if (ext != ".ogg" && ext != ".mp3" && ext != ".wav" && ext != ".wma") continue;
    idx.emplace(norm(file.substr(0, dot)), rel);
  }
  return idx;
}

std::string AudioExport::resolve(const std::string& cat, const std::string& name) {
  const std::string want = norm(base_name(name));
  std::vector<std::string> order;
  if (cat == "cry" || cat == "bgs") {
    order = {cat};
  } else {
    order.push_back(cat);
    for (const char* c : {"bgm", "me", "se"})
      if (cat != c) order.push_back(c);
  }
  for (const std::string& c : order) {
    const auto& idx = dir_index(c);
    auto it = idx.find(want);
    if (it != idx.end()) return it->second;
  }
  if (cat == "se") {
    const auto& idx = dir_index("steps");
    auto it = idx.find(want);
    if (it != idx.end()) return it->second;
  }
  return "";
}

std::string AudioExport::setting(const std::string& name, const std::string& fallback) const {
  const RValue* v = game_.constant(name);
  return v && v->kind == RValue::Kind::Str && !v->s.empty() ? v->s : fallback;
}

// IF's GenOneStyle title (IntroScreen.rb) picks its own track; Essentials'
// default is $data_system.title_bgm.
std::string AudioExport::title_bgm() {
  for (const std::string& f : game_.scripts()) {
    if (f.substr(f.rfind('/') + 1) != "IntroScreen.rb") continue;
    const std::string src = scrub_utf8(game_.read_text(f));
    size_t p = src.find("class GenOneStyle");
    if (p == std::string::npos) break;
    for (p = src.find("bgm", p); p != std::string::npos; p = src.find("bgm", p + 1)) {
      if (p > 0 && is_word(static_cast<unsigned char>(src[p - 1]))) continue;
      size_t q = p + 3;
      while (q < src.size() && is_space(src[q])) q++;
      if (q >= src.size() || src[q] != '=') continue;
      // `bgm = "Track"`, or since 6.9.5 `bgm = Settings::KANTO ? "Track" : "other"`:
      // the first name on the line that the game folder has.
      const size_t eol = std::min(src.find('\n', q), src.size());
      while ((q = src.find('"', q)) < eol) {
        const size_t end = src.find('"', q + 1);
        if (end >= eol) break;
        const std::string own = src.substr(q + 1, end - q - 1);
        if (!own.empty() && !resolve("bgm", own).empty()) return own;
        q = end + 1;
      }
      break;
    }
    break;
  }
  if (const Marshal* sm = game_.load("System.rxdata")) {
    const MNode& x = sm->ivar(sm->root(), "title_bgm");
    if (x.type != MType::Nil) return to_s(*sm, sm->ivar(x, "name"));
  }
  return "";
}

bool AudioExport::build(PackWriter* out) {
  std::map<std::pair<std::string, uint32_t>, std::string> want;  // [cat, key] => file
  auto add = [&](const std::string& cat, const std::string& name) {
    if (name.empty()) return;
    const std::string src = resolve(cat, name);
    if (src.empty()) {
      report.missing.push_back(cat + "/" + name);
      return;
    }
    want.emplace(std::make_pair(cat, key(cat, name)), src);
  };

  // The maps that start a background sound of their own, or silence it. One
  // whose file is missing changes nothing.
  std::map<int, MapBgm> ambience;
  for (int id : maps_) {
    const Marshal* m = game_.map(id);
    if (!m || !truthy(m->ivar(m->root(), "autoplay_bgs"))) continue;
    const MNode& b = m->ivar(m->root(), "bgs");
    if (b.type == MType::Nil) continue;
    const std::string name = to_s(*m, m->ivar(b, "name"));
    if (!name.empty() && resolve("bgs", name).empty()) continue;
    const MNode &volume = m->ivar(b, "volume"), &pitch = m->ivar(b, "pitch");
    ambience[id] = {name, true, truthy(volume) ? to_i(volume) : 80, truthy(pitch) ? to_i(pitch) : 100};
    add("bgs", name);
  }
  std::map<int, MapBgm> maps;
  for (int id : maps_) {
    const Marshal* m = game_.map(id);
    if (!m) continue;
    const MNode& b = m->ivar(m->root(), "bgm");
    const bool autoplay = truthy(m->ivar(m->root(), "autoplay_bgm"));
    std::string name = b.type == MType::Nil ? "" : to_s(*m, m->ivar(b, "name"));
    auto num = [&](const char* iv) {
      if (b.type == MType::Nil) return int64_t{100};
      const MNode& v = m->ivar(b, iv);
      return truthy(v) ? to_i(v) : int64_t{100};
    };
    maps[id] = {autoplay ? name : "", autoplay && !name.empty(), num("volume"), num("pitch")};
  }
  for (const auto& [id, mb] : maps) add("bgm", mb.name);
  for (const char* cat : {"bgm", "me", "se", "bgs"}) {
    auto it = refs_.by_cat.find(cat);
    if (it != refs_.by_cat.end())
      for (const std::string& n : it->second) add(cat, n);
  }
  std::map<std::string, std::string> trainers;
  if (game_.exists("Data/trainer_types.dat"))
    if (const Marshal* tt = game_.load("trainer_types.dat"))
      for (const std::string& t : trainer_types_) {
        const MNode& node = tt->get_sym(tt->root(), t.c_str());
        if (node.type == MType::Nil) continue;
        const std::string bgm = to_s(*tt, tt->ivar(node, "battle_BGM"));
        if (!bgm.empty()) trainers[t] = bgm;
      }
  for (const auto& [t, name] : trainers) add("bgm", name);
  add("me", "Item get");
  add("me", "Key item get");
  add("me", "Voltorb Flip Win");
  add("me", "match_call");
  add("me", "Pkmn get");
  for (const char* se : {"PC open", "PC access", "PC close", "BW_exp", "Paralyze3", "GUI storage pick up"}) add("se", se);
  for (const char* n : {"rocketQuest", "Register phone", "Voltorb Flip Game Over", "SlotsWin", "SlotsBigWin"}) add("me", n);
  // The roaming Pokémon's (world_weather.cpp).
  for (const char* n : {"Legendary Birds", "Pokemon HeartGold and SoulSilver - Wild Pokemon Battle (Kanto)"}) add("bgm", n);
  add("bgm", "ultra_metropolis");  // where darkness has spread (world_darkness.cpp)
  for (const char* n : {"SlotsCoin", "SlotsStop", "Voltorb Flip Explosion", "Voltorb Flip Level Dropped",
                        "Voltorb Flip Mark", "Voltorb Flip Point", "Voltorb Flip Tile", "Battle ball shake",
                        "Battle recall", "Battle throw", "Battle ball hit", "Battle jump to ball",
                        "Battle ball drop", "Battle catch click", "step_tall_grass", "wooden_bridge",
                        "puddle", "Cut", "Rock Smash"})
    add("se", n);
  for (const std::string& n : anim_sounds(game_)) add("se", n);
  for (const std::string& n : battle_sounds(game_)) add("anim", n);
  for (const char* n : {"Battle damage normal", "Battle damage weak", "Battle damage super"}) add("se", n);

  const MNode* md = nullptr;
  const Marshal* mdm = game_.exists("Data/metadata.dat") ? game_.load("metadata.dat") : nullptr;
  if (mdm && mdm->root().type == MType::Hash) {
    const MNode& n = mdm->get_int(mdm->root(), 0);
    if (n.type != MType::Nil) md = &n;
  }
  auto meta = [&](const char* iv, const char* fallback) {
    const std::string s = md ? to_s(*mdm, mdm->ivar(*md, iv)) : "";
    return s.empty() ? std::string(fallback) : s;
  };
  const Marshal* sm = game_.load("System.rxdata");
  // "\0" stands for Ruby's nil, which ADEF writes as 0 (an empty name still gets a key).
  const std::string nil(1, '\0');
  auto se_name = [&](const char* iv) {
    if (!sm) return nil;
    const MNode& x = sm->ivar(sm->root(), iv);
    return x.type == MType::Nil ? nil : to_s(*sm, sm->ivar(x, "name"));
  };
  // pbPlayCursorSE & co.: the system's sound, or Essentials' own when it names none.
  auto gui_se = [&](const char* iv, const char* fallback) {
    const std::string s = se_name(iv);
    return (s == nil || s.empty()) && !resolve("se", fallback).empty() ? std::string(fallback) : s;
  };
  const std::string title = title_bgm();
  const std::pair<const char*, std::string> defaults[] = {
      {"bgm", meta("wild_battle_BGM", "Battle wild")},
      {"bgm", meta("trainer_battle_BGM", "Battle trainer")},
      {"me", setting("WILD_VICTORY_MUSIC", "wild-victory")},
      {"me", setting("TRAINER_VICTORY_MUSIC", "trainer-victory")},
      {"me", setting("LEADER_VICTORY_MUSIC", "Battle victory leader")},
      {"me", meta("wild_capture_ME", "Battle capture success")},
      {"bgm", "Evolution"},
      {"me", "Evolution success"},
      {"se", gui_se("cursor_se", "GUI sel cursor")},
      {"se", gui_se("decision_se", "GUI sel decision")},
      {"se", gui_se("cancel_se", "GUI sel cancel")},
      {"se", gui_se("buzzer_se", "GUI sel buzzer")},
      {"se", se_name("save_se")},
      {"me", "Pokemon Healing"},
      {"me", "Item get"},
      {"bgm", title.empty() ? nil : title},
      {"bgm", "Credits"},
      {"bgm", meta("surf_BGM", "Surfing")},
      {"bgm", meta("bicycle_BGM", "Bicycle")},
  };
  for (const auto& [cat, name] : defaults)
    if (name != nil) add(cat, name);
  for (const auto& [id, sym] : species_) {
    const std::string src = resolve("cry", sym);
    if (!src.empty()) want.emplace(std::make_pair(std::string("cry"), pif::symbol_hash(("cry/" + std::to_string(id)).c_str())), src);
  }

  struct Entry {
    uint32_t key;
    int cat;
    int codec;
    std::string rel;
    uint32_t size;
  };
  std::vector<Entry> entries;
  for (auto& [ck, src] : want) {
    std::vector<uint8_t> bytes;
    audio::Codec codec;
    if (!game_.files().read(src, bytes) || !audio::sniff_codec(bytes.data(), bytes.size(), &codec)) {
      report.missing.push_back(ck.first + ": " + src.substr(src.rfind('/') + 1) + " (not ogg, mp3 or wav)");
      continue;
    }
    entries.push_back({ck.second, cat_id(ck.first), static_cast<int>(codec), src, static_cast<uint32_t>(bytes.size())});
  }
  std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.key < b.key; });
  // The sound files themselves are streamed from the game when the pack is written.
  Bytes idx;
  std::vector<PackPart> dat;
  uint32_t dat_size = 0;
  idx.u16(static_cast<int64_t>(entries.size())).u16(0);
  for (const Entry& e : entries) {
    idx.u32(e.key).u32(dat_size).u32(e.size).u8(e.cat).u8(e.codec).u16(0);
    PackPart p;
    p.files = &game_.files();
    p.rel = e.rel;
    p.size = e.size;
    p.pad = (4 - e.size % 4) % 4;
    dat_size += p.length();
    dat.push_back(std::move(p));
  }
  auto map_table = [](const std::map<int, MapBgm>& list, const char* cat) {
    Bytes b;
    b.u16(static_cast<int64_t>(list.size())).u16(0);
    for (const auto& [id, mb] : list)
      b.u16(id).u8(mb.autoplay ? 1 : 0).u8(clamp(mb.volume, 0, 255)).u8(clamp(mb.pitch, 0, 255)).u8(0).u16(0)
          .u32(mb.name.empty() ? 0 : key(cat, mb.name));
    return std::move(b.b);
  };
  std::vector<std::pair<uint32_t, uint32_t>> trn;
  for (const auto& [t, name] : trainers) trn.push_back({pif::symbol_hash(t.c_str()), key("bgm", name)});
  std::sort(trn.begin(), trn.end());
  Bytes atrn;
  atrn.u16(static_cast<int64_t>(trn.size())).u16(0);
  for (const auto& [h, k] : trn) atrn.u32(h).u32(k);
  Bytes adef;
  for (const auto& [cat, name] : defaults) adef.u32(name == nil ? 0 : key(cat, name));
  report.tracks = static_cast<int>(entries.size());
  report.bytes = dat_size;
  out->add("AIDX", std::move(idx.b));
  out->add("AMAP", map_table(maps, "bgm"));
  out->add("ABGS", map_table(ambience, "bgs"));
  out->add("ATRN", std::move(atrn.b));
  out->add("ADEF", std::move(adef.b));
  out->add_parts("ADAT", std::move(dat));
  return true;
}

}  // namespace pif::convert
