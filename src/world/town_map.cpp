#include "world/town_map.h"

#include "world/game_state.h"
#include "world/world.h"

namespace pif::world {

namespace {
uint32_t rd16(const uint8_t* p) { return p[0] | static_cast<uint32_t>(p[1]) << 8; }
uint32_t rd32(const uint8_t* p) { return rd16(p) | rd16(p + 2) << 16; }
constexpr int kVarCity = 291, kVarCityNumber = 14;  // reset_pokemart_variables
}  // namespace

void TownMap::load(const PackRecord& r) {
  rec_ = r;
  places_ = maps_ = 0;
  if (!r || r.size < 4) return;
  const uint32_t places = rd16(r.data), maps = rd16(r.data + 2), text = 4 + 16 * places + 4 * maps;
  if (text > r.size || (places && (text == r.size || r.data[r.size - 1] != 0))) return;
  places_ = static_cast<int>(places);
  maps_ = static_cast<int>(maps);
}

const char* TownMap::text(uint32_t offset) const {
  return offset < rec_.size ? reinterpret_cast<const char*>(rec_.data + offset) : "";
}

bool TownMap::get(int i, Place* out) const {
  if (i < 0 || i >= places_) return false;
  const uint8_t* p = rec_.data + 4 + 16 * i;
  out->x = p[0];
  out->y = p[1];
  out->map = static_cast<int>(rd16(p + 2));
  out->fly_x = static_cast<int>(rd16(p + 4));
  out->fly_y = static_cast<int>(rd16(p + 6));
  out->name = text(rd32(p + 8));
  out->detail = text(rd32(p + 12));
  return true;
}

int TownMap::at(int x, int y) const {
  for (int i = 0; i < places_; ++i) {
    const uint8_t* p = rec_.data + 4 + 16 * i;
    if (p[0] == x && p[1] == y) return i;
  }
  return -1;
}

bool TownMap::locate(int map, int* x, int* y) const {
  const uint8_t* maps = rec_.data + 4 + 16 * places_;
  int lo = 0, hi = maps_;  // sorted by id
  while (lo < hi) {
    const int mid = (lo + hi) / 2;
    const uint8_t* p = maps + 4 * mid;
    const int id = static_cast<int>(rd16(p));
    if (id == map) {
      *x = p[2];
      *y = p[3];
      return true;
    }
    if (id < map) lo = mid + 1;
    else hi = mid;
  }
  return false;
}

namespace {
constexpr const char* kNotAlone = "It can't be used when you have someone with you.";
}

const char* fly_problem(const GameState& gs) {
  // Pinkan Island keeps the party and the Bag until its boat leaves.
  if (gs.on_trip()) return "Can't use that here.";
  if (!gs.badges) return "Sorry, a new Badge is required.";  // BADGE_FOR_TELEPORT is 1
  if (gs.follower_count > 0) return kNotAlone;
  return gs.outdoor ? nullptr : "Can't use that here.";
}

const char* dig_problem(const GameState& gs) {
  if (gs.escape_map <= 0 || gs.on_trip()) return "Can't use that here.";
  return gs.follower_count > 0 ? kNotAlone : nullptr;
}

// A move from the party menu, or the Teleporter from the Bag, once the player
// has picked where to go.
void World::use_field_move() {
  const GameState::FieldMove m = gs_->field_move;
  gs_->field_move = GameState::FieldMove{};
  if (!m.move || current_ < 0 || main_.running() || msg_.active || transferring()) return;
  char text[160];
  field_move_ = m;
  if (m.move == symbol_hash("DIG")) {
    if (const char* why = dig_problem(*gs_)) return say(why);
    const char* where = scripts_ ? scripts_->map_name(gs_->escape_map) : "";
    if (where[0]) std::snprintf(text, sizeof text, "Want to escape from here and return to %s?", where);
    else std::snprintf(text, sizeof text, "Want to escape from here?");
    return ask(text, Field::DigAsk);
  }
  if (const char* why = fly_problem(*gs_)) return say(why);
  if (m.map <= 0) return;
  if (m.move == symbol_hash("TELEPORTER")) {
    std::snprintf(text, sizeof text, "%s used the teleporter!", gs_->player_name);
  } else {
    const bool known = m.slot >= 0 && m.slot < gs_->party.count;
    std::snprintf(text, sizeof text, "%s used %s!", known ? mon_name(gs_->party.mons[m.slot]) : gs_->player_name,
                  m.move == symbol_hash("FLY") ? "Fly" : "Teleport");
  }
  say(text, Field::FlyGo);
}

// pbFly: the escape point and the Poké Mart's city are forgotten; the
// transfer ends surfing, and cycling where that isn't allowed.
void World::fly_away() {
  gs_->set_variable(kVarCity, 0);
  gs_->set_variable(kVarCityNumber, 0);
  gs_->escape_map = 0;
  transfer(field_move_.map, field_move_.x, field_move_.y, kDown);
}

}  // namespace pif::world
