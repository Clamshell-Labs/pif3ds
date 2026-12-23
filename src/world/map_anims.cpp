#include "world/map_anims.h"

#include "audio/pack.h"
#include "world/world.h"

namespace pif::world {

namespace {
uint16_t rd16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
int rds16(const uint8_t* p) { return static_cast<int16_t>(rd16(p)); }
uint32_t rd32(const uint8_t* p) { return rd16(p) | static_cast<uint32_t>(rd16(p + 2)) << 16; }
}  // namespace

bool AnimData::get(int id, MapAnimInfo* out) const {
  if (!rec_ || rec_.size < 4 || id <= 0 || id >= rd16(rec_.data) || 4 + 4u * rd16(rec_.data) > rec_.size) return false;
  const uint32_t at = rd32(rec_.data + 4 + 4 * id);
  if (!at || at > rec_.size || rec_.size - at < 12) return false;
  const uint8_t* p = rec_.data + at;
  *out = MapAnimInfo{};
  out->sheet = rd32(p);
  out->hue = rds16(p + 4);
  out->position = p[6];
  out->fps = p[7] ? p[7] : 20;
  out->frames = p[8];
  out->sounds = p[9];
  const uint32_t starts = 12 + 8u * out->sounds, cells = starts + 2u * ((out->frames + 2u) & ~1u);
  if (rec_.size - at < cells) return false;
  out->sounds_at = p + 12;
  out->starts = p + starts;
  out->cells = p + cells;
  return rec_.size - at - cells >= 12u * rd16(out->starts + 2 * out->frames);
}

int MapAnimInfo::cell_count(int frame) const {
  if (frame < 0 || frame >= frames) return 0;
  return rd16(starts + 2 * frame + 2) - rd16(starts + 2 * frame);
}

AnimCell MapAnimInfo::cell(int frame, int i) const {
  const uint8_t* p = cells + 12 * (rd16(starts + 2 * frame) + i);
  AnimCell c;
  c.pattern = p[0];
  c.opacity = p[1];
  c.blend = p[2];
  c.mirror = p[3] != 0;
  c.x = rds16(p + 4);
  c.y = rds16(p + 6);
  c.zoom = rds16(p + 8);
  c.angle = rds16(p + 10);
  return c;
}

uint32_t MapAnimInfo::sound(int i, int* frame, int* volume, int* pitch) const {
  const uint8_t* p = sounds_at + 8 * i;
  *frame = p[0];
  *volume = p[1];
  *pitch = p[2];
  return rd32(p + 4);
}

// ---------------------------------------------------------------------------
// World

MapAnim* World::new_anim(int id, int height) {
  MapAnimInfo info;
  if (!anim_data_.get(id, &info) || info.frames == 0) return nullptr;
  for (MapAnim& a : anims_)
    if (!a.id) {
      a = MapAnim{};
      a.id = static_cast<int16_t>(id);
      a.height = static_cast<uint8_t>(height);
      return &a;
    }
  return nullptr;
}

void World::animate_tile(int id, int slot, int x, int y, int height) {
  if (MapAnim* a = new_anim(id, height)) {
    a->on_tile = true;
    a->slot = static_cast<int8_t>(slot);
    a->generation = slots_[slot].generation;
    a->x = static_cast<int16_t>(x);
    a->y = static_cast<int16_t>(y);
  }
}

void World::show_animation(int target, int id, int map_id, int event_id) {
  int slot = current_, ev = -1;
  if (target != kCharPlayer && !find_event(map_id, target == kCharThis ? event_id : target, &slot, &ev)) return;
  if (MapAnim* a = new_anim(id, 3)) {
    a->slot = static_cast<int8_t>(slot);
    a->generation = slots_[slot].generation;
    a->ev = static_cast<int16_t>(ev);
  }
}

int World::anim_length(int id) const {
  MapAnimInfo info;
  return anim_data_.get(id, &info) ? info.frames * 60 / info.fps : 0;
}

void World::update_anims() {
  if (smashing_.slot >= 0) {
    MapSlot& s = slots_[smashing_.slot];
    if (!s.used || s.generation != smashing_.generation) {
      smashing_.slot = -1;
    } else if (!s.ev[smashing_.ev].route.forcing) {
      s.ev[smashing_.ev].erased = true;
      setup_page(s, smashing_.ev, -1);
      smashing_.slot = -1;
    }
  }
  for (MapAnim& a : anims_) {
    MapAnimInfo info;
    if (!a.id) continue;
    const bool gone = (a.on_tile || a.ev >= 0) && (!slots_[a.slot].used || slots_[a.slot].generation != a.generation);
    if (gone || !anim_data_.get(a.id, &info) || a.t * info.fps / 60 >= info.frames) {
      a.id = 0;
      continue;
    }
    const int frame = a.t++ * info.fps / 60;
    if (frame == a.frame) continue;
    a.frame = static_cast<int16_t>(frame);
    for (int i = 0; i < info.sounds; ++i) {
      int at, volume, pitch;
      const uint32_t key = info.sound(i, &at, &volume, &pitch);
      if (at == frame) push_audio(AudioCmd{AudioCmd::Kind::Se, key, volume, pitch, 0});
    }
  }
}

// terrainTagEffectsOnStep and WaterEffect.rb: someone stepped on this tile.
void World::step_effects(int slot, int x, int y, bool is_player) {
  const MapSlot& s = slots_[slot];
  int cx, cy;
  camera(400, 240, &cx, &cy);
  const int sx = (s.ox + x) * kTilePx - cx, sy = (s.oy + y) * kTilePx - cy;
  if (sx < -32 || sx > 416 || sy < -16 || sy > 272) return;  // out of sight
  const int tag = s.map.terrain_tag_at(x, y, pass_);
  if (terrain_ && (terrain_->get(static_cast<uint8_t>(tag)) & kShowsGrassRustle)) animate_tile(kAnimGrass, slot, x, y, 1);
  const bool water = tag == 5 || tag == 6 || tag == 7 || tag == 9 || tag == 27;
  if (tag == 16 || (gs_->surfing && water)) {
    animate_tile(kAnimPuddle, slot, x, y, 0);
    if (is_player && tag == 16 && !gs_->surfing)
      push_audio(AudioCmd{AudioCmd::Kind::Se, audio::sound_key(audio::Cat::Se, "puddle"), 30, 100, 0});
  }
}

}  // namespace pif::world
