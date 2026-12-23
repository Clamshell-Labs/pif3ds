#include "world/events.h"

#include "core/bytes.h"

namespace pif::world {

namespace {
constexpr uint32_t kEventSize = 12;
constexpr uint32_t kPageSize = 32;
}  // namespace

bool EventTable::load(const PackView& pack, uint16_t tile_count, int sheet_count) {
  *this = EventTable{};
  const PackRecord r = pack.find(fourcc("EVNT"));
  if (!r) return true;
  if (r.size < 8) return false;
  const uint32_t n = rd16(r.data), pn = rd16(r.data + 2);
  if (r.size != 8 + n * kEventSize + pn * kPageSize) return false;
  events_ = r.data + 8;
  pages_ = events_ + n * kEventSize;
  count_ = static_cast<int>(n);
  page_count_ = static_cast<int>(pn);
  for (int i = 0; i < count_; ++i) {
    const EventInfo e = event(i);
    if (e.first_page + e.page_count > page_count_) return false;
  }
  for (int i = 0; i < page_count_; ++i) {
    const EventPage p = page(i);
    if (p.sheet != kNoSheet && p.sheet >= sheet_count) return false;
    if (p.tile != 0xFFFF && p.tile >= tile_count) return false;
    if (p.self_ch > 3) return false;
  }
  escr_ = pack.find(fourcc("ESCR"));
  if (escr_) {
    if (escr_.size < 4 || rd16(escr_.data) != page_count_ || 4u + 8u * page_count_ > escr_.size) return false;
    for (int i = 0; i < page_count_; ++i) {
      const uint8_t* e = escr_.data + 4 + 8 * i;
      if (static_cast<uint64_t>(rd32(e)) + rd16(e + 4) > escr_.size) return false;
    }
  }
  return true;
}

Script EventTable::script(int page) const {
  if (!escr_ || page < 0 || page >= page_count_) return {};
  const uint8_t* e = escr_.data + 4 + 8 * page;
  return Script{escr_.data + rd32(e), rd16(e + 4)};
}

const uint8_t* EventTable::route(int page, size_t* size) const {
  const Script s = script(page);
  if (!s) return nullptr;
  const uint16_t addr = rd16(escr_.data + 4 + 8 * page + 6);
  if (addr == 0xFFFF || addr >= s.size) return nullptr;
  *size = route_size(s.base + addr, s.size - addr);
  return *size ? s.base + addr : nullptr;
}

EventInfo EventTable::event(int i) const {
  const uint8_t* p = events_ + i * kEventSize;
  return EventInfo{rd16(p), static_cast<int16_t>(rd16(p + 2)), static_cast<int16_t>(rd16(p + 4)), rd16(p + 6),
                   rd16(p + 8), p[10]};
}

EventPage EventTable::page(int index) const {
  const uint8_t* p = pages_ + index * kPageSize;
  EventPage g;
  g.cond = p[0];
  g.self_ch = p[1];
  g.switch1 = rd16(p + 2);
  g.switch2 = rd16(p + 4);
  g.variable_id = rd16(p + 6);
  g.variable_value = rd16(p + 8);
  g.sheet = rd16(p + 10);
  g.tile = rd16(p + 12);
  g.dir = p[14];
  g.pattern = p[15];
  g.opacity = p[16];
  g.trigger = p[17];
  g.move_type = p[18];
  g.move_speed = p[19];
  g.move_freq = p[20];
  g.flags = p[21];
  return g;
}

int EventTable::active_page(int i, int map_id, const GameState& gs, SwitchSource* switches) const {
  const EventInfo e = event(i);
  auto on = [&](int id) { return switches ? switches->switch_value(id, map_id, e.id) : gs.switch_on(id); };
  for (int k = e.page_count - 1; k >= 0; --k) {
    const EventPage p = page(e.first_page + k);
    if ((p.cond & kCondSwitch1) && !on(p.switch1)) continue;
    if ((p.cond & kCondSwitch2) && !on(p.switch2)) continue;
    if ((p.cond & kCondVariable) && gs.variable(p.variable_id) < p.variable_value) continue;
    if ((p.cond & kCondSelf) && !gs.self_switch(map_id, e.id, p.self_ch)) continue;
    return e.first_page + k;
  }
  return -1;
}

}  // namespace pif::world
