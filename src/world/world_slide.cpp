// Tiles that carry the player on: ice, water currents and waterfalls
// (pbSlideOnIce, pbSlideOnWater, pbAscendWaterfall, pbDescendWaterfall), and
// the sound of steps in the grass (terrainTagEffectsOnStep).
#include <cstdio>

#include "audio/pack.h"
#include "world/world.h"

namespace pif::world {

namespace {
constexpr int kBadgeWaterfall = 10;  // Settings::BADGE_FOR_WATERFALL
constexpr uint32_t kFalls = kWaterfall | kWaterfallCrest;
}  // namespace

// A step just ended.
void World::begin_slide() {
  const Player& p = player_;
  const uint32_t t = terrain_at(p.x, p.y);
  slide_dir_ = p.dir;
  if (t & kFalls) {
    if (gs_->surfing && p.dir == kDown && (terrain_at(p.x, p.y + 1) & kFalls)) slide_ = Slide::Fall;
  } else if (t & kIce) {
    slide_ = Slide::Ice;
  } else if (t & kWaterCurrent) {
    slide_ = Slide::Current;
  }
}

// The way a current flows: the one side its tile is open to.
int World::flow_at(int x, int y) const {
  PassState on_foot;
  on_foot.bridge = pass_.bridge;
  for (int d : {kUp, kLeft, kRight, kDown})
    if (tile_passable(slots_[current_], x, y, d, on_foot)) return d;
  return 0;
}

// The next step of a slide, or its end.
void World::continue_slide() {
  Player& p = player_;
  const uint32_t t = terrain_at(p.x, p.y);
  if (slide_ == Slide::Fall) {
    const int nx = p.x + dir_dx(slide_dir_), ny = p.y + dir_dy(slide_dir_);
    int si, lx, ly;
    if ((!(t & kFalls) && !(terrain_at(nx, ny) & kFalls)) || (!(t & kFalls) && slide_off_) || !locate(nx, ny, &si, &lx, &ly)) {
      slide_ = Slide::None;
      return;
    }
    slide_off_ = true;
    p.dir = slide_dir_;
    p.speed = kRunSpeed;
    begin_step(dir_dx(slide_dir_), dir_dy(slide_dir_));
    return;
  }
  int dir = slide_dir_;
  bool on = (t & (slide_ == Slide::Ice ? kIce : kWaterCurrent)) && player_can_pass(p.x, p.y, dir);
  if (on && slide_ == Slide::Current) {
    dir = flow_at(p.x, p.y);
    on = dir && player_can_pass(p.x, p.y, dir);
  }
  if (!on) {
    slide_ = Slide::None;
    return;
  }
  p.speed = kRunSpeed;
  move_generic(dir);
}

// pbWaterfall
bool World::try_waterfall() {
  if ((badge_count() < kBadgeWaterfall || mon_with_move(symbol_hash("WATERFALL")) < 0) &&
      gs_->item_quantity(symbol_hash("JETPACK")) <= 0) {
    say("A wall of water is crashing down with a mighty roar.");
    return true;
  }
  ask("It's a large waterfall. Would you like to use Waterfall?", Field::WaterfallAsk);
  return true;
}

void World::climb_waterfall() {
  const Player& p = player_;
  if (p.dir != kUp || !(terrain_at(p.x, p.y - 1) & kFalls)) return;
  slide_ = Slide::Fall;
  slide_dir_ = kUp;
  slide_off_ = false;
}

void World::step_sound() {
  const char* name = nullptr;
  switch (terrain_tag_at(player_.x, player_.y)) {
    case 2: case 10: case 11: case 14: case 24: case 25: case 26: case 36: case 37: case 47: name = "step_tall_grass"; break;
    case 39: case 40: name = "wooden_bridge"; break;
    default: return;
  }
  push_audio(AudioCmd{AudioCmd::Kind::Se, audio::sound_key(audio::Cat::Se, name), static_cast<int>(25 + frame_ % 16),
                      static_cast<int>(90 + frame_ % 21), 0});
}

}  // namespace pif::world
