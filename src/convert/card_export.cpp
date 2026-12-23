#include "convert/card_export.h"

#include <algorithm>
#include <cctype>

#include "core/symbol.h"

namespace pif::convert {

namespace {
const char kFolder[] = "Trainer Card/backgrounds/";

struct Card {
  std::string id;
  int64_t needs = 0;  // a switch
  std::string city;
};

std::string downcase(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// getDisplayedName: "MOON_LAKE" -> "Moon Lake", "flags/MEW_FLAG" -> "Team Mew Flag".
std::string shown_name(const std::string& id) {
  std::string s = downcase(id);
  if (s.compare(0, 6, "flags/") == 0) s = "team " + s.substr(6);
  std::string out;
  bool start = true;
  for (char c : s) {
    if (c == '_' || c == ' ') {
      start = true;
      continue;
    }
    if (start && !out.empty()) out += ' ';
    out += start ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
    start = false;
  }
  return out;
}

// In purchaseCardBackground's order, then what the art gallery sells.
std::vector<Card> cards(Game& game) {
  std::vector<Card> found;
  if (const RValue* v = game.constant("CARD_BACKGROUND_CITY_EXCLUSIVES"))
    for (const auto& [id, city] : v->pairs) found.push_back({id.s, 0, city.s});
  if (const RValue* v = game.constant("CARD_BACKGROUND_DEFAULT_PURCHASABLE"))
    for (const RValue& id : v->items) found.push_back({id.s, 0, ""});
  if (const RValue* v = game.constant("CARD_BACKGROUND_UNLOCKABLES"))
    for (const auto& [id, needs] : v->pairs) found.push_back({id.s, needs.i, ""});
  const size_t shop = found.size();
  for (const std::string& path : game.files().list("Graphics/Pictures/Trainer Card/backgrounds/flags")) {
    const std::string file = path.substr(path.rfind('/') + 1), end = "_FLAG.png";
    if (file.size() > end.size() && file.compare(file.size() - end.size(), end.size(), end) == 0)
      found.push_back({"flags/" + file.substr(0, file.size() - 4), 0xFFFF, ""});
  }
  std::sort(found.begin() + static_cast<std::ptrdiff_t>(shop), found.end(), [](const Card& a, const Card& b) { return a.id < b.id; });
  found.push_back({"500000", 0xFFFF, ""});
  found.erase(std::remove_if(found.begin(), found.end(),
                             [&](const Card& c) { return !game.exists("Graphics/Pictures/" + (kFolder + c.id) + ".png"); }),
              found.end());
  return found;
}
}  // namespace

std::vector<uint8_t> card_record(Game& game) {
  const std::vector<Card> list = cards(game);
  StringTable strings(4 + 16 * list.size());
  Bytes out;
  out.u16(static_cast<int64_t>(list.size())).u16(0);
  for (const Card& c : list) {
    out.u32(symbol_hash((kFolder + c.id).c_str())).u32(c.city.empty() ? 0 : symbol_hash(c.city.c_str()));
    out.u16(c.needs).u16(0).u32(strings.add(shown_name(c.id)));
  }
  out.raw(strings.bytes());
  return std::move(out.b);
}

std::vector<std::pair<std::string, std::string>> card_pictures(Game& game) {
  std::vector<std::pair<std::string, std::string>> out;
  auto add = [&](const std::string& name, const std::string& path) {
    if (game.exists("Graphics/" + path)) out.emplace_back(name, path);
  };
  for (const char* n : {"overlay", "overlay_postgame", "icon_badges"})
    add(std::string("Trainer Card/") + n, std::string("Pictures/Trainer Card/") + n + ".png");
  add("teamFlagFrame", "Pictures/teamFlagFrame.png");
  for (const Card& c : cards(game)) add(kFolder + c.id, "Pictures/" + (kFolder + c.id) + ".png");
  // What the player on it holds; the player is drawn from wear.pak.
  std::vector<std::string> balls = game.files().list("Graphics/Characters/player/balls");
  std::vector<std::string> names;
  for (const std::string& path : balls) {
    const std::string file = path.substr(path.rfind('/') + 1);
    if (file.size() > 4 && file.compare(file.size() - 4, 4, ".png") == 0) names.push_back(file.substr(0, file.size() - 4));
  }
  std::sort(names.begin(), names.end());
  for (const std::string& n : names) add(n, "Characters/player/balls/" + n + ".png");  // by the item's own symbol
  // The same balls as they are thrown in battle (screens/battle.cpp).
  for (const std::string& n : names) {
    add(n + "/thrown", "Battle animations/ball_" + n + ".png");
    add(n + "/open", "Battle animations/ball_" + n + "_open.png");
  }
  return out;
}

}  // namespace pif::convert
