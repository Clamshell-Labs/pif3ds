#include "convert/wear_export.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>

#include "convert/json.h"
#include "core/symbol.h"

namespace pif::convert {

namespace {

const char kPlayer[] = "Graphics/Characters/player/";
const char* const kActions[] = {"walk", "run", "bike", "surf", "dive", "trainer"};
const char* const kSkins[] = {"default", "1", "2", "3", "4", "5", "6"};

std::string downcase(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string upcase(std::string s) {
  for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

// The PNG files under the player's folder, by their path there: folders as
// they are, since the game lists those, file names in lower case.
std::map<std::string, std::string> pictures(Game& game) {
  std::map<std::string, std::string> found;
  const size_t skip = sizeof kPlayer - 1;
  for (const char* dir : {"base", "hat", "hair", "clothes"})
    for (const std::string& path : game.files().list_recursive(std::string(kPlayer) + dir)) {
      const size_t slash = path.rfind('/');
      const std::string name = downcase(path.substr(slash + 1));
      if (name.size() > 4 && name.compare(name.size() - 4, 4, ".png") == 0) found[path.substr(skip, slash + 1 - skip) + name] = path;
    }
  return found;
}

constexpr int kWallpapers = 84;  // PokemonStorage#allWallpapers

struct Item {
  std::string id, name, description;
  int64_t price = 0;
  std::vector<std::string> tags;
  int looks = 0;  // hair: its colours; others: 1 if there is a picture
};

struct Wear {
  std::vector<Item> items[3];                               // hats, hairstyles, clothes, in the game's order
  std::vector<std::pair<std::string, std::string>> files;  // name in wear.pak, path
};

void split(const std::string& list, const std::string& prefix, std::vector<std::string>* out) {
  for (size_t p = 0; p <= list.size();) {
    size_t e = std::min(list.find(',', p), list.size());
    size_t a = p, z = e;
    while (a < z && std::isspace(static_cast<unsigned char>(list[a]))) ++a;
    while (z > a && std::isspace(static_cast<unsigned char>(list[z - 1]))) --z;
    if (z > a) out->push_back(upcase(prefix + list.substr(a, z - a)));
    p = e + 1;
  }
}

Wear wear(Game& game) {
  static const char* const kFiles[3] = {"hats", "hairstyles", "clothes"};
  Wear w;
  const std::map<std::string, std::string> have = pictures(game);
  auto add = [&](const std::string& name, const std::string& path) {
    const auto it = have.find(path);
    if (it == have.end()) return false;
    w.files.emplace_back(name, it->second);
    return true;
  };
  auto file = [](const std::string& dir, const std::string& name) { return dir + "/" + downcase(name) + ".png"; };
  for (const std::string skin : kSkins)
    for (const std::string action : kActions)
      add("base_" + action + "_" + skin,
          action == "trainer" ? file("base/trainer", action + "_" + skin) : file("base/overworld/" + skin, action + "_" + skin));
  auto add_clothes = [&](const std::string& id) {
    bool walks = false;
    for (const std::string action : kActions) {
      const std::string name = "clothes_" + action + "_" + id;
      if (add(name, file("clothes/" + id, name)) && action == "walk") walks = true;
    }
    return walks;
  };
  add_clothes("temp");  // what the game shows when a picture is missing
  for (int kind = 0; kind < 3; ++kind) {
    std::vector<JsonRow> rows;
    if (!parse_json_rows(game.read_text(std::string("Data/outfits/") + kFiles[kind] + "_data.json"), &rows)) continue;
    std::map<std::string, size_t> where;
    for (const JsonRow& r : rows) {
      Item it;
      it.id = r.get("id");
      if (it.id.empty()) continue;
      it.name = r.get("name");
      it.description = r.get("description");
      it.price = std::strtoll(r.get("price").c_str(), nullptr, 10);
      split(r.get("tags"), "", &it.tags);
      split(r.get("storelocation"), "", &it.tags);
      split(r.get("regiontags"), "", &it.tags);
      if (kind != 1) split(r.get("pokemontags"), "pokemon-", &it.tags);
      const auto [at, fresh] = where.emplace(it.id, w.items[kind].size());
      if (!fresh) {
        it.looks = w.items[kind][at->second].looks;
        w.items[kind][at->second] = std::move(it);
        continue;
      }
      if (kind == 0) {
        it.looks = add("hat_" + it.id, file("hat/" + it.id, "hat_" + it.id));
        add("hat_trainer_" + it.id, file("hat/" + it.id, "hat_trainer_" + it.id));
      } else if (kind == 1) {
        for (int v = 1; v <= 9; ++v) {
          const std::string tail = std::to_string(v) + "_" + it.id;
          if (!add("hair_" + tail, file("hair/" + it.id, "hair_" + tail))) break;
          add("hair_trainer_" + tail, file("hair/" + it.id, "hair_trainer_" + tail));
          it.looks = v;
        }
      } else {
        it.looks = add_clothes(it.id);
      }
      w.items[kind].push_back(std::move(it));
    }
  }
  return w;
}
}  // namespace

std::vector<uint8_t> wear_record(Game& game) {
  const Wear w = wear(game);
  size_t n = 0, tags = 0;
  for (const auto& list : w.items)
    for (const Item& it : list) ++n, tags += it.tags.size();
  StringTable strings(8 + 24 * n + 4 * tags);
  Bytes out, pool;
  for (const auto& list : w.items) out.u16(static_cast<int64_t>(list.size()));
  out.u16(static_cast<int64_t>(tags));
  for (const auto& list : w.items)
    for (const Item& it : list) {
      out.u32(symbol_hash(it.id.c_str())).u32(strings.add(it.id)).u32(strings.add(it.name)).u32(strings.add(it.description));
      out.u32(clamp(it.price, 0, 9999999)).u16(static_cast<int64_t>(pool.size() / 4));
      out.u8(static_cast<int64_t>(it.tags.size())).u8(it.looks);
      for (const std::string& t : it.tags) pool.u32(symbol_hash(t.c_str()));
    }
  out.raw(pool.b).raw(strings.bytes());
  return std::move(out.b);
}

bool wear_pack(Game& game, PackWriter* out) {
  Wear w = wear(game);
  // The PC boxes' wallpapers are read the same way.
  for (int i = 0; i < kWallpapers; ++i) {
    const std::string path = "Graphics/Pictures/Storage/Wallpapers/box_" + std::to_string(i) + ".png";
    if (game.files().exists(path)) w.files.emplace_back("wallpaper_" + std::to_string(i), path);
  }
  std::stable_sort(w.files.begin(), w.files.end(),
                   [](const auto& a, const auto& b) { return symbol_hash(a.first.c_str()) < symbol_hash(b.first.c_str()); });
  Bytes index;
  std::vector<PackPart> data;
  uint32_t at = 0;
  index.u32(static_cast<int64_t>(w.files.size()));
  for (const auto& [name, path] : w.files) {
    std::vector<uint8_t> bytes;
    if (!game.files().read(path, bytes)) return false;
    PackPart p;
    p.files = &game.files();
    p.rel = path;
    p.size = static_cast<uint32_t>(bytes.size());
    p.pad = (4 - p.size % 4) % 4;
    index.u32(symbol_hash(name.c_str())).u32(at).u32(p.size);
    at += p.length();
    data.push_back(std::move(p));
  }
  return out->add("WIDX", std::move(index.b)) && out->add_parts("WDAT", std::move(data));
}

}  // namespace pif::convert
