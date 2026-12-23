#include "convert/data_export.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <regex>
#include <cctype>
#include <cstring>

#include "convert/anim_export.h"
#include "convert/card_export.h"
#include "convert/town_map_export.h"
#include "convert/wear_export.h"
#include "world/wear_offsets.h"
#include "convert/chars.h"
#include "convert/limits.h"
#include "core/symbol.h"

namespace pif::convert {

namespace {
// Bit positions; must match src/world/terrain.h.
const char* const kTerrainFlags[] = {"ledge", "shows_grass_rustle", "land_wild_encounters", "double_wild_encounters",
                                     "can_surf", "can_fish", "can_dive", "waterfall", "waterfall_crest", "deep_bush",
                                     "must_walk", "ice", "ignore_passability", "bridge", "waterCurrent",
                                     "shows_reflections"};
constexpr int kTerrainSlots = 64;

const char* const kNatives[] = {
#define PIF_CNATIVE(name, lo, hi) name,
#include "convert/natives_table.inc"
#undef PIF_CNATIVE
};

bool truthy_rv(const RValue* v) { return v && v->kind != RValue::Kind::Nil && v->kind != RValue::Kind::False; }

// The logo sits on the 400x240 top screen above a 96 px fusion pair.
constexpr int kLogoMaxW = 240, kLogoMaxH = 160;

Image trim(const Image& img) {
  int x0 = img.w, y0 = img.h, x1 = -1, y1 = -1;
  for (int y = 0; y < img.h; ++y)
    for (int x = 0; x < img.w; ++x) {
      if (img.rgba[(static_cast<size_t>(y) * img.w + x) * 4 + 3] == 0) continue;
      x0 = std::min(x0, x);
      x1 = std::max(x1, x);
      y0 = std::min(y0, y);
      y1 = y;
    }
  if (x1 < 0) return img;
  return img.crop(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
}

// Area-average resample with premultiplied alpha (TitleExport.area_downscale).
Image area_downscale(const Image& src, int w, int h) {
  const double sx = static_cast<double>(src.w) / w, sy = static_cast<double>(src.h) / h;
  struct Span {
    int k;
    double wt;
  };
  auto spans = [](int n, double step, int limit) {
    std::vector<std::vector<Span>> out(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
      const double a = i * step, b = a + step;
      const int end = std::min(static_cast<int>(std::ceil(b)), limit);
      for (int k = static_cast<int>(std::floor(a)); k < end; ++k)
        out[static_cast<size_t>(i)].push_back({k, std::min(b, static_cast<double>(k + 1)) - std::max(a, static_cast<double>(k))});
    }
    return out;
  };
  const auto xs = spans(w, sx, src.w), ys = spans(h, sy, src.h);
  Image out(w, h);
  for (int oy = 0; oy < h; ++oy)
    for (int ox = 0; ox < w; ++ox) {
      double r = 0, g = 0, b = 0, a = 0, wsum = 0;
      for (const Span& y : ys[static_cast<size_t>(oy)]) {
        for (const Span& x : xs[static_cast<size_t>(ox)]) {
          const double wt = x.wt * y.wt;
          const uint8_t* p = &src.rgba[(static_cast<size_t>(y.k) * src.w + x.k) * 4];
          const double al = p[3] * wt;
          r += p[0] * al;
          g += p[1] * al;
          b += p[2] * al;
          a += al;
          wsum += wt;
        }
      }
      uint8_t* o = &out.rgba[(static_cast<size_t>(oy) * w + ox) * 4];
      if (a <= 0.0) continue;
      auto c = [](double v) { return static_cast<uint8_t>(clamp(static_cast<int64_t>(std::round(v)), 0, 255)); };
      o[0] = c(r / a), o[1] = c(g / a), o[2] = c(b / a), o[3] = c(a / wsum);
    }
  return out;
}
}  // namespace

bool DataExport::build(std::vector<Record>* out, const std::vector<int64_t>& common_events,
                       const std::vector<uint8_t>& logo_png) {
  std::vector<uint8_t> terr, chdr, chtx;
  if (!terrain_record(&terr) || !player_records(&chdr, &chtx)) return false;
  std::vector<Record> mon_records;
  if (!mons_.records(&mon_records)) {
    error_ = mons_.error();
    return false;
  }
  out->push_back({"TERR", std::move(terr)});
  out->push_back({"CHDR", std::move(chdr)});
  out->push_back({"CHTX", std::move(chtx)});
  std::vector<uint8_t> cevt;
  if (!common_events_record(common_events, &cevt)) return false;
  out->push_back({"CEVT", std::move(cevt)});
  out->push_back({"SSWS", script_switches()});
  out->push_back({"NATV", natives_record()});
  out->push_back({"ITMN", item_names()});
  out->push_back({"ITMD", item_details()});
  for (Record& r : mon_records) out->push_back(std::move(r));
  std::vector<uint8_t> logo, cred;
  if (logo_record(logo_png, &logo)) out->push_back({"LOGO", std::move(logo)});
  if (credits_record(&cred)) out->push_back({"CRED", std::move(cred)});
  out->push_back({"QUST", quest_record()});
  std::vector<uint8_t> art;
  if (game_art_record(&art)) out->push_back({"GART", std::move(art)});
  if (weather_art_record(&art)) out->push_back({"WTHR", std::move(art)});
  out->push_back({"PICT", pictures_record()});
  out->push_back({"MNAM", map_names()});
  out->push_back({"ANIM", anim_record(game_)});
  out->push_back({"CARD", card_record(game_)});
  out->push_back({"WEAR", wear_record(game_)});
  out->push_back({"TMAP", town_map_record(game_)});
  return true;
}

// GART: the slot machine's and Voltorb Flip's images (GameArt in game_art.rb).
bool DataExport::game_art_record(std::vector<uint8_t>* out) {
  static const char* const kSlots[] = {"bg", "images", "ReelOverlay", "numbers", "lights", "line1", "line2", "line3a",
                                       "line3b", "insert", "press", "stop", "win", "lose", "bonus"};
  static const char* const kFlip[] = {"boardbg", "tiles", "cursor", "memo", "numbersScore", "numbersSmall",
                                      "explosion", "flipAnimation"};
  std::vector<std::pair<std::string, std::string>> files;
  for (const char* n : kSlots) files.emplace_back("Pictures/Slot Machine", n);
  for (const char* n : kFlip) files.emplace_back("Pictures/Voltorb Flip", n);
  return art_record(files, out);
}

// WTHR: the weather's particles and tile, in the order of world::WeatherArt.
bool DataExport::weather_art_record(std::vector<uint8_t>* out) {
  std::vector<std::pair<std::string, std::string>> files;
  for (const char* n : {"rain_1", "rain_2", "rain_3", "rain_4", "storm_1", "storm_2", "storm_3", "storm_4", "hail_1",
                        "hail_2", "hail_3", "sandstorm_1", "sandstorm_2", "sandstorm_3", "sandstorm_4",
                        "sandstorm_tile", "wind1", "wind2", "wind3", "windleaf1", "windleaf2"})
    files.emplace_back("Weather", n);
  return art_record(files, out);
}

// PICT: the files of the pictures events show, as they are (GameArt.pictures).
std::vector<uint8_t> DataExport::pictures_record() {
  static const char* const kFiles[] = {
      "LE.PNG", "021-Normal01.png", "darkness.png", "darkness_half.png", "darkness_half2.png", "telescope1png.png",
      "particles.png", "hexatrc.png", "arceus_rings.png", "arceus_rings2.png", "arceus_1.jpg", "arceus_2.jpg",
      "arceus_3.jpg", "arceus_4.jpg", "arceus_5.jpg", "arceus_6.jpg", "arceus_7.jpg", "arceus_8.jpg", "arceus_9.jpg",
      "nightmare1.png", "nightmare2.png", "nightmare3.png", "nightmare4.png", "nightmare_karma3.png",
      "nightmare_karma4.png", "nightmare_karma5.png", "nightmare_karma6.png", "nightmare_karma7.png",
      "nightmare_karma8.png"};
  std::vector<std::pair<uint32_t, std::vector<uint8_t>>> found;
  for (const std::string file : kFiles) {
    std::vector<uint8_t> bytes;
    if (game_.files().read("Graphics/Pictures/" + file, bytes) && !bytes.empty())
      found.emplace_back(symbol_hash(file.substr(0, file.rfind('.')).c_str()), std::move(bytes));
  }
  // What events put behind the maps and over them, by folder.
  static const char* const kBackdrops[] = {
      "Fogs/001-Fog01", "Fogs/010-Water04", "Fogs/1461432291450", "Fogs/caustic1", "Fogs/spotlight_band",
      "Fogs/spotlight_dark", "Fogs/spotlight_manager", "Fogs/spotlight_meloetta",
      "Panoramas/0482d73974b353d0bb5caee12b1eb78f", "Panoramas/1461432291450", "Panoramas/Nightsky",
      "Panoramas/Nightsky_large", "Panoramas/black", "Panoramas/blank", "Panoramas/cyber", "Panoramas/safari",
      "Panoramas/sky_pan", "Panoramas/violetgym"};
  for (const std::string file : kBackdrops) {
    std::vector<uint8_t> bytes;
    if (game_.files().read("Graphics/" + file + ".png", bytes) && !bytes.empty())
      found.emplace_back(symbol_hash(file.c_str()), std::move(bytes));
  }
  for (const std::string& name : anim_sheets(game_)) {
    std::vector<uint8_t> bytes;
    if (game_.files().read("Graphics/Animations/" + name + ".png", bytes) && !bytes.empty())
      found.emplace_back(symbol_hash(("Animations/" + name).c_str()), std::move(bytes));
  }
  for (const auto& list : {card_pictures(game_), town_map_pictures(game_)})
    for (const auto& [name, path] : list) {
      std::vector<uint8_t> bytes;
      if (game_.files().read("Graphics/" + path, bytes) && !bytes.empty())
        found.emplace_back(symbol_hash(name.c_str()), std::move(bytes));
    }
  Bytes index, body;
  const size_t base = 4 + 12 * found.size();
  for (const auto& [name, bytes] : found) {
    index.u32(name).u32(static_cast<int64_t>(base + body.size())).u32(static_cast<int64_t>(bytes.size()));
    body.raw(bytes);
    while (body.size() % 4) body.u8(0);
  }
  Bytes b;
  b.u16(static_cast<int64_t>(found.size())).u16(0).raw(index.b).raw(body.b);
  return std::move(b.b);
}

// MNAM: every map's name, by id.
std::vector<uint8_t> DataExport::map_names() {
  std::map<int64_t, std::string> names;
  if (const Marshal* infos = game_.load("MapInfos.rxdata"))
    for (const auto& kv : infos->root().pairs)
      names[to_i(infos->at(kv.first))] = to_s(*infos, infos->ivar(infos->at(kv.second), "name"));
  Bytes index, body;
  const size_t base = 4 + 8 * names.size();
  for (const auto& [id, name] : names) {
    index.u16(id).u16(0).u32(static_cast<int64_t>(base + body.size()));
    for (char c : name) body.u8(static_cast<uint8_t>(c));
    body.u8(0);
  }
  Bytes b;
  b.u16(static_cast<int64_t>(names.size())).u16(0).raw(index.b).raw(body.b);
  return std::move(b.b);
}

bool DataExport::art_record(const std::vector<std::pair<std::string, std::string>>& files, std::vector<uint8_t>* out) {
  Bytes index, body;
  const size_t base = 4 + 8 * files.size();
  for (const auto& [dir, name] : files) {
    Image img;
    if (!game_.image(dir, name, &img)) return false;
    bool exact;
    img = img.half(&exact);
    std::map<uint32_t, int> palette;
    std::vector<uint32_t> colours;
    std::vector<uint8_t> pixels;
    for (size_t i = 0; i < img.rgba.size(); i += 4) {
      const uint8_t* p = &img.rgba[i];
      const uint32_t c = p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24;
      const auto [it, added] = palette.emplace(c, static_cast<int>(colours.size()));
      if (added) colours.push_back(c);
      if (colours.size() > 256) return false;
      pixels.push_back(static_cast<uint8_t>(it->second));
    }
    index.u32(static_cast<int64_t>(base + body.size())).u16(img.w).u16(img.h);
    body.u16(static_cast<int64_t>(colours.size())).u16(0);
    for (uint32_t c : colours) body.u32(c);
    body.raw(pixels);
    while (body.size() % 4) body.u8(0);
  }
  Bytes b;
  b.u16(static_cast<int64_t>(files.size())).u16(0).raw(index.b).raw(body.b);
  *out = std::move(b.b);
  return true;
}

// CEVT: the common events the maps call, the one the Emergency Whistle runs
// (106), the nightmare's effects that run by themselves, and the ones those call.
bool DataExport::common_events_record(const std::vector<int64_t>& ids, std::vector<uint8_t>* out) {
  const Marshal* cm = game_.exists("Data/CommonEvents.rxdata") ? game_.load("CommonEvents.rxdata") : nullptr;
  std::map<int64_t, const MNode*> want;
  std::vector<int64_t> todo(ids.begin(), ids.end());
  for (int64_t id : {106, 86, 88, 89}) todo.push_back(id);
  for (size_t k = 0; k < todo.size(); ++k) {
    const int64_t id = todo[k];
    if (want.count(id) || !cm || id < 0) continue;
    const MNode& ce = cm->item(cm->root(), static_cast<size_t>(id));
    if (ce.type == MType::Nil) continue;
    want[id] = &ce;
    for (int ci : cm->ivar(ce, "list").items) {
      const MNode& c = cm->at(ci);
      if (to_i(cm->ivar(c, "code")) == 117) todo.push_back(to_i(cm->item(cm->ivar(c, "parameters"), 0)));
    }
  }
  const int64_t count = want.empty() ? 0 : want.rbegin()->first + 1;
  Bytes index, body;
  const size_t base = 4 + 12 * static_cast<size_t>(count);
  for (int64_t id = 0; id < count; ++id) {
    auto it = want.find(id);
    if (it == want.end()) {
      index.u32(0).u16(0).u8(0).u8(0).u16(0).u16(0);
      continue;
    }
    EventCompiler compiler(*cm, coverage, nullptr, [this](const std::string& n) { return game_.constant(n); }, audio);
    std::vector<uint8_t> blob;
    int route = -1;
    if (!compiler.compile(cm->ivar(*it->second, "list"), nullptr, &blob, &route, &error_)) return false;
    index.u32(static_cast<int64_t>(base + body.size())).u16(static_cast<int64_t>(blob.size()));
    index.u8(to_i(cm->ivar(*it->second, "trigger"))).u8(0).u16(to_i(cm->ivar(*it->second, "switch_id"))).u16(0);
    body.raw(blob);
  }
  Bytes b;
  b.u16(count).u16(0).raw(index.b).raw(body.b);
  *out = std::move(b.b);
  return true;
}

// SSWS: switches named "s:<ruby>" that the compiler can translate.
std::vector<uint8_t> DataExport::script_switches() {
  std::vector<std::pair<int64_t, std::vector<uint8_t>>> list;
  if (const Marshal* sm = game_.load("System.rxdata")) {
    const MNode& names = sm->ivar(sm->root(), "switches");
    EventCompiler compiler(*sm, coverage, nullptr, [this](const std::string& n) { return game_.constant(n); }, audio);
    for (size_t id = 0; id < names.items.size(); ++id) {
      const std::string n = to_s(*sm, sm->at(names.items[id]));
      if (n.rfind("s:", 0) != 0) continue;
      std::vector<uint8_t> blob;
      if (compiler.compile_expression(n.substr(2), &blob)) list.push_back({static_cast<int64_t>(id), std::move(blob)});
    }
  }
  Bytes index, body;
  const size_t base = 4 + 12 * list.size();
  for (const auto& e : list) {
    index.u16(e.first).u16(0).u32(static_cast<int64_t>(base + body.size())).u16(static_cast<int64_t>(e.second.size())).u16(0);
    body.raw(e.second);
  }
  Bytes b;
  b.u16(static_cast<int64_t>(list.size())).u16(0).raw(index.b).raw(body.b);
  return b.b;
}

bool DataExport::terrain_record(std::vector<uint8_t>* out) {
  std::vector<RValue> regs;
  if (!game_.table("TerrainTag", false, &regs) || regs.empty()) {
    error_ = "no GameData::TerrainTag.register calls found";
    return false;
  }
  uint32_t table[kTerrainSlots] = {};
  for (const RValue& h : regs) {
    const RValue* n = h.get("id_number");
    if (!n || !n->is_int() || n->i < 0 || n->i >= kTerrainSlots) continue;
    uint32_t bits = 0;
    for (int i = 0; i < 16; ++i)
      if (truthy_rv(h.get(kTerrainFlags[i]))) bits |= 1u << i;
    table[n->i] = bits;  // later registrations win
  }
  Bytes b;
  for (uint32_t v : table) b.u32(v);
  *out = std::move(b.b);
  return true;
}

std::vector<uint8_t> DataExport::natives_record() {
  Bytes b;
  b.u16(static_cast<int64_t>(sizeof kNatives / sizeof *kNatives));
  for (const char* n : kNatives) b.raw(std::string(n)).u8(0);
  return b.b;
}

std::vector<const MNode*> DataExport::sorted_items(const Marshal& m) const {
  std::vector<const MNode*> items;
  for (const auto& kv : m.root().pairs) items.push_back(&m.at(kv.second));
  std::stable_sort(items.begin(), items.end(), [&](const MNode* a, const MNode* b) {
    return pif::symbol_hash(m.ivar(*a, "id").s.c_str()) < pif::symbol_hash(m.ivar(*b, "id").s.c_str());
  });
  return items;
}

std::vector<uint8_t> DataExport::item_names() {
  const Marshal* m = game_.exists("Data/items.dat") ? game_.load("items.dat") : nullptr;
  std::vector<const MNode*> items;
  if (m) items = sorted_items(*m);
  StringTable strings(4 + 16 * items.size());
  Bytes index;
  for (const MNode* it : items) {
    index.u32(pif::symbol_hash(m->ivar(*it, "id").s.c_str()));
    index.u32(strings.add(to_s(*m, m->ivar(*it, "real_name"))));
    index.u32(strings.add(to_s(*m, m->ivar(*it, "real_name_plural"))));
    index.u16(to_i(m->ivar(*it, "id_number"))).u8(to_i(m->ivar(*it, "pocket"))).u8(0);
  }
  Bytes out;
  out.u16(static_cast<int64_t>(items.size())).u16(0).raw(index.b).raw(strings.bytes());
  return out.b;
}

std::vector<uint8_t> DataExport::item_details() {
  const Marshal* m = game_.exists("Data/items.dat") ? game_.load("items.dat") : nullptr;
  std::vector<const MNode*> items;
  if (m) items = sorted_items(*m);
  StringTable strings(4 + 12 * items.size());
  Bytes index;
  for (const MNode* it : items) {
    index.u32(strings.add(to_s(*m, m->ivar(*it, "real_description"))));
    index.u32(clamp(to_i(m->ivar(*it, "price")), 0, 0xFFFFFFFFll));
    index.u8(to_i(m->ivar(*it, "field_use"))).u8(to_i(m->ivar(*it, "battle_use")));
    index.u8(to_i(m->ivar(*it, "type"))).u8(0);
  }
  Bytes out;
  out.u16(static_cast<int64_t>(items.size())).u16(0).raw(index.b).raw(strings.bytes());
  return out.b;
}

// Default outfits composited once (PlayerExport): boy walk, boy run, girl walk,
// girl run, boy bike, boy surf, girl bike, girl surf, then what the player
// surfs on: the board and one per species shape; then boy dive, girl dive and
// the Pokémon underwater: without one ("Head", as in the game), then per shape.
bool DataExport::player_records(std::vector<uint8_t>* chdr, std::vector<uint8_t>* chtx) {
  static const char* const kOutfits[][2] = {{"red", "3_red"}, {"leaf", "3_leaf"}};
  static const char* const kActions[] = {"walk", "run", "bike", "surf", "dive"};
  const std::string folder = "Characters/player";
  CharacterAtlas atlas;
  auto add_player = [&](const char* const* wear, int a) {
    const std::string outfit = wear[0], hair = wear[1];
    const std::string action = kActions[a];
    const bool surf = a == 3;
    Image img;
    if (!game_.image(folder + "/base/overworld/default", action + "_default", &img)) {
      error_ = "player base sprite for " + action + " not found";
      return false;
    }
    Image layer;
    if (game_.image(folder + "/clothes/" + outfit, "clothes_" + action + "_" + outfit, &layer)) img.over(layer, 0, 0);
    const int fw = img.w / 4, fh = img.h / 4;
    const size_t us = hair.find('_');
    const std::string version = hair.substr(0, us), name = hair.substr(us + 1);
    // Sprite_Hair: one column per pattern, but always the first while surfing.
    if (game_.image(folder + "/hair/" + name, "hair_" + version + "_" + name, &layer))
      for (int f = 0; f < 16; ++f) {
        const int row = f / 4, col = f % 4, c = surf ? 0 : col;
        const int8_t* o = world::kWearOffsets[a][row][c];
        img.over(layer.crop(c * fw, row * fh, fw, fh), col * fw + o[0], row * fh + o[1]);
      }
    // Sprite_Wearable: the hat is one column, raised 2 px on odd patterns.
    if (game_.image(folder + "/hat/" + outfit, "hat_" + outfit, &layer))
      for (int f = 0; f < 16; ++f) {
        const int row = f / 4, col = f % 4;
        const int8_t* o = world::kWearOffsets[a][row][col];
        img.over(layer.crop(0, row * fh, std::min(fw, layer.w), fh), col * fw + o[0], row * fh + o[1] - (col & 1) * 2);
      }
    if (atlas.add(img, "player_" + outfit + "_" + action) < 0) {
      error_ = "player sheet too small";
      return false;
    }
    return true;
  };
  for (int k = 0; k < 8; ++k)
    if (!add_player(kOutfits[k / 2 % 2], k / 4 * 2 + k % 2)) return false;
  for (int i = 0; i <= kShapeCount; ++i) {
    const std::string shape = i ? kShapes[i - 1] : "board";
    Image img;
    if (!game_.image(folder + "/surf_base", "surfmon_" + shape, &img) || atlas.add(img, "surfmon_" + shape) < 0) {
      error_ = "surf sprite for " + shape + " not found";
      return false;
    }
  }
  for (const auto& wear : kOutfits)
    if (!add_player(wear, 4)) return false;
  for (int i = 0; i <= kShapeCount; ++i) {
    const std::string shape = i ? kShapes[i - 1] : "Head";
    Image img;
    if (!game_.image(folder + "/surf_base", "divemon_" + shape, &img) || atlas.add(img, i ? "divemon_" + shape : "divemon") < 0) {
      error_ = "dive sprite for " + shape + " not found";
      return false;
    }
  }
  return atlas.build(chdr, chtx, &error_);
}

bool DataExport::logo_record(const std::vector<uint8_t>& logo_png, std::vector<uint8_t>* out) {
  Image src;
  bool ok = false;
  if (!logo_png.empty()) {
    ok = decode_png(logo_png.data(), logo_png.size(), &src, nullptr);
  } else {
    for (const char* rel : {"Graphics/Titles/pokelogo.png", "Graphics/Titles/PokemonInfiniteFusionLogo_Main_25.png"}) {
      std::vector<uint8_t> buf;
      if (game_.files().read(rel, buf) && (ok = decode_png(buf.data(), buf.size(), &src, nullptr))) break;
    }
  }
  if (!ok) return false;
  src = trim(src);
  const double scale = std::min({static_cast<double>(kLogoMaxW) / src.w, static_cast<double>(kLogoMaxH) / src.h, 1.0});
  const int w = std::max(static_cast<int>(std::round(src.w * scale)), 1);
  const int h = std::max(static_cast<int>(std::round(src.h * scale)), 1);
  const Image img = scale < 1.0 ? area_downscale(src, w, h) : src;
  Bytes b;
  b.u16(img.w).u16(img.h).raw(img.rgba);
  *out = std::move(b.b);
  return true;
}

std::string DataExport::spriter_credits() {
  const std::string text = game_.read_text(game_.sprite_credits_path());
  if (text.empty()) return "";
  std::vector<std::pair<std::string, int>> counts;  // insertion order
  std::map<std::string, size_t> where;
  size_t p = 0;
  while (p < text.size()) {
    size_t e = text.find('\n', p);
    if (e == std::string::npos) e = text.size();
    std::string line = scrub_utf8(text.substr(p, e - p));
    p = e + 1;
    // String#strip, then split(",")[1] (trailing empty fields dropped).
    size_t a = 0, z = line.size();
    while (a < z && (std::isspace(static_cast<unsigned char>(line[a])) || line[a] == '\0')) ++a;
    while (z > a && (std::isspace(static_cast<unsigned char>(line[z - 1])) || line[z - 1] == '\0')) --z;
    line = line.substr(a, z - a);
    const size_t c1 = line.find(',');
    if (c1 == std::string::npos) continue;
    size_t c2 = line.find(',', c1 + 1);
    std::string name = line.substr(c1 + 1, c2 == std::string::npos ? std::string::npos : c2 - c1 - 1);
    if (name.empty()) continue;
    auto it = where.find(name);
    if (it == where.end()) {
      where[name] = counts.size();
      counts.emplace_back(name, 1);
    } else {
      ++counts[it->second].second;
    }
  }
  std::stable_sort(counts.begin(), counts.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
  std::string out;
  for (size_t i = 0; i < counts.size() && i < 100; ++i) out += counts[i].first + ((i & 1) ? "\n" : "<s>");
  return out;
}

// QUST: the quests of Quests.rb and TRQuests.rb, sorted by id hash.
std::vector<uint8_t> DataExport::quest_record() {
  static const char* const kKinds[] = {"HotelQuest", "FieldQuest", "LegendaryQuest", "TRQuest", "MainQuest"};
  static const std::regex line_re(
      R"~(^\s*"(\w+)"\s*=>\s*Quest\.new\(\s*"\w+",\s*_INTL\("((?:[^"\\]|\\.)*)"\),\s*_INTL\("((?:[^"\\]|\\.)*)"[^"]*"[^"]*",\s*_INTL\("[^"]*"\),\s*(\w+)Color\))~");
  struct Quest {
    std::string name, desc;
    int kind;
  };
  auto text = [](const std::string& s) {
    std::string t;
    for (size_t i = 0; i < s.size(); ++i) t += s[i] == '\\' && i + 1 < s.size() ? s[++i] : s[i];
    const size_t p = t.find(" ({1}/{2})");
    if (p != std::string::npos) t.erase(p, 10);
    while (!t.empty() && std::isspace(static_cast<unsigned char>(t.back()))) t.pop_back();
    size_t b = 0;
    while (b < t.size() && std::isspace(static_cast<unsigned char>(t[b]))) ++b;
    return t.substr(b);
  };
  std::map<uint32_t, Quest> list;
  for (const std::string& f : game_.scripts()) {
    const std::string base = f.substr(f.rfind('/') + 1);
    if (base != "Quests.rb" && base != "TRQuests.rb") continue;
    const std::string src = scrub_utf8(game_.read_text(f));
    for (size_t at = 0; at < src.size();) {
      size_t e = src.find('\n', at);
      if (e == std::string::npos) e = src.size();
      const std::string line = src.substr(at, e - at);
      at = e + 1;
      std::smatch m;
      if (line.find("Quest.new(") == std::string::npos || line.size() > kMaxEventScript || !std::regex_search(line, m, line_re)) continue;
      Quest q{text(m[2]), text(m[3]), 0};
      for (int k = 0; k < 5; ++k)
        if (m[4] == kKinds[k]) q.kind = k;
      list.emplace(pif::symbol_hash(m[1].str().c_str()), std::move(q));
    }
  }
  Bytes index, strings;
  const size_t base = 4 + 16 * list.size();
  auto add = [&](const std::string& s) {
    const uint32_t at = static_cast<uint32_t>(base + strings.b.size());
    strings.raw(std::vector<uint8_t>(s.begin(), s.end())).u8(0);
    return at;
  };
  for (const auto& kv : list) {
    const uint32_t name = add(kv.second.name), desc = add(kv.second.desc);
    index.u32(kv.first).u32(name).u32(desc).u8(kv.second.kind).u8(0).u8(0).u8(0);
  }
  Bytes out;
  out.u16(static_cast<int64_t>(list.size())).u16(0).raw(index.b).raw(strings.b);
  return out.b;
}

bool DataExport::credits_record(std::vector<uint8_t>* out) {
  // /CREDIT(?:_KANTO)?\s*=\s*<<_END_\n(.*?)\n_END_/m, first match in the first file that has one.
  auto find_heredoc = [](const std::string& src, std::string* body) {
    for (size_t p = 0; (p = src.find("CREDIT", p)) != std::string::npos; ++p) {
      size_t q = p + 6;
      if (src.compare(q, 6, "_KANTO") == 0) q += 6;
      while (q < src.size() && std::isspace(static_cast<unsigned char>(src[q]))) ++q;
      if (q >= src.size() || src[q] != '=') continue;
      ++q;
      while (q < src.size() && std::isspace(static_cast<unsigned char>(src[q]))) ++q;
      if (src.compare(q, 8, "<<_END_\n") != 0) continue;
      q += 8;
      const size_t e = src.find("\n_END_", q > 0 ? q - 1 : q);
      if (e == std::string::npos) continue;
      *body = e >= q ? src.substr(q, e - q) : std::string();
      return true;
    }
    return false;
  };
  std::string text;
  bool found = false;
  for (const std::string& f : game_.scripts()) {
    const std::string base = f.substr(f.rfind('/') + 1);
    auto ends = [&](const char* suf) {
      const size_t n = std::strlen(suf);
      return base.size() >= n && base.compare(base.size() - n, n, suf) == 0;
    };
    if (!ends("UI_Credits.rb") && !ends("CREDITS_KANTO.rb")) continue;
    if ((found = find_heredoc(scrub_utf8(game_.read_text(f)), &text))) break;
  }
  if (!found) return false;
  auto replace_all = [](std::string& s, const std::string& from, const std::string& to) {
    for (size_t p = 0; (p = s.find(from, p)) != std::string::npos; p += to.size()) s.replace(p, from.size(), to);
  };
  replace_all(text, "{SPRITER_CREDITS}", spriter_credits());
  // Whole lines that are just a placeholder go, with their newline; then trailing blanks per line.
  std::string lines;
  size_t p = 0;
  while (p <= text.size()) {
    size_t e = text.find('\n', p);
    const bool last = e == std::string::npos;
    std::string line = text.substr(p, last ? std::string::npos : e - p);
    const bool drop_start = line.rfind("{INSERTS_PLUGIN_CREDITS_DO_NOT_REMOVE}", 0) == 0 || line.rfind("{CC_CREDITS}", 0) == 0;
    if (drop_start) {
      line.erase(0, line[1] == 'I' ? 38 : 12);
      if (line.empty()) {
        if (last) break;
        p = e + 1;
        continue;  // the placeholder and its newline
      }
    }
    while (!line.empty() && (line.back() == ' ' || line.back() == '\t')) line.pop_back();
    lines += line;
    if (last) break;
    lines += '\n';
    p = e + 1;
  }
  out->assign(lines.begin(), lines.end());
  return true;
}

}  // namespace pif::convert
