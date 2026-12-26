#include "screens/memo.h"

#include <cstdio>
#include <ctime>

#include "ui/theme.h"

namespace pif::screens {

namespace {
constexpr const char* kMonths[12] = {"January", "February", "March",     "April",   "May",      "June",
                                     "July",    "August",   "September", "October", "November", "December"};
// In mon::Stat's order: HP, Attack, Defense, Sp. Atk, Sp. Def, Speed.
constexpr const char* kCharacter[mon::kStatCount][5] = {
    {"Loves to eat.", "Takes plenty of siestas.", "Nods off a lot.", "Scatters things often.", "Likes to relax."},
    {"Proud of its power.", "Likes to thrash about.", "A little quick tempered.", "Likes to fight.", "Quick tempered."},
    {"Sturdy body.", "Capable of taking hits.", "Highly persistent.", "Good endurance.", "Good perseverance."},
    {"Highly curious.", "Mischievous.", "Thoroughly cunning.", "Often lost in thought.", "Very finicky."},
    {"Strong willed.", "Somewhat vain.", "Strongly defiant.", "Hates to lose.", "Somewhat stubborn."},
    {"Likes to run.", "Alert to sounds.", "Impetuous and silly.", "Somewhat of a clown.", "Quick to flee."},
};

const char* character(const mon::Pokemon& m) {
  constexpr int kOrder[] = {mon::kHp, mon::kAtk, mon::kDef, mon::kSpeed, mon::kSpAtk, mon::kSpDef};
  int best = -1;
  for (int i = 0; i < mon::kStatCount; ++i) {
    const int stat = kOrder[(i + m.personal_id % mon::kStatCount) % mon::kStatCount];
    if (best < 0 || m.iv[stat] > m.iv[best]) best = stat;
  }
  return kCharacter[best][m.iv[best] % 5];
}
}  // namespace

void write_memo(const mon::MonData& data, const world::ScriptData* maps, const mon::Pokemon& m, MemoText* out) {
  *out = MemoText{};
  const auto add = [out](const char* format, const char* text, bool place = false) {
    if (out->n >= MemoText::kMax) return;
    out->place[out->n] = place;
    std::snprintf(out->line[out->n++], sizeof out->line[0], format, text);
  };
  const auto date = [&add](uint32_t seconds) {
    const std::time_t t = static_cast<std::time_t>(seconds);
    const std::tm* tm = seconds ? std::gmtime(&t) : nullptr;  // the console's clock already is local time
    if (!tm) return;
    char text[40];
    std::snprintf(text, sizeof text, "%d %s, %d", tm->tm_mday, kMonths[tm->tm_mon % 12], tm->tm_year + 1900);
    add("%s", text);
  };
  const auto map = [maps](int id) { return maps && id > 0 ? maps->map_name(id) : ""; };
  const char* place = m.memo.day_care ? "Day-Care Couple" : map(m.obtain_map);
  if (m.egg()) {
    date(m.memo.received);
    add(place[0] ? "A mysterious Pok\xC3\xA9mon Egg" : "A mysterious Pok\xC3\xA9mon Egg.", "");
    if (place[0]) {
      add("received from", "");
      add("%s.", place, true);
    }
    return;
  }
  add("%s nature.", data.nature_name(m.nature));
  date(m.memo.received);
  add("%s", place[0] ? place : "Faraway place", true);
  char level[8];
  std::snprintf(level, sizeof level, "%u", m.obtain_level);
  switch (m.memo.method) {
    case mon::Memo::Met: add("Met at Lv. %s.", level); break;
    case mon::Memo::Egg: add("Egg received.", ""); break;
    case mon::Memo::Traded: add("Traded at Lv. %s.", level); break;
    case mon::Memo::Fateful: add("Had a fateful encounter at Lv. %s.", level); break;
    default: break;
  }
  if (m.memo.method == mon::Memo::Egg) {
    date(m.memo.hatched);
    const char* where = map(m.memo.hatched_map);
    add("%s", where[0] ? where : "Faraway place", true);
    add("Egg hatched.", "");
  }
  add("%s", character(m));
}

void draw_memo(ui::Painter& p, const MemoText& t, float x, float y, int step, float size, float depth) {
  const ui::Theme& th = ui::theme();
  for (int i = 0; i < t.n; ++i, y += static_cast<float>(step))
    p.text(x, y, t.line[i], size, t.place[i] ? (th.pixel ? 0xD83020FFu : th.accent) : th.text, ui::Align::Left, depth);
}

}  // namespace pif::screens
