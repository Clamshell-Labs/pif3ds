#include "battle/fx_player.h"

#include <algorithm>
#include <cmath>

namespace pif::battle {

namespace {
// PokeBattle_SceneConstants: the middle of the user's and the target's picture.
constexpr float kUserX = 128, kUserY = 224, kTargetX = 384, kTargetY = 96;
constexpr int kFoeZ = 45, kMineZ = 50;

// The colour over the picture, and grey with it: half of the way there, as
// near as one colour gets to taking a picture's own away.
uint32_t tint_of(const FxCell& c) {
  float rgb[3] = {128, 128, 128}, a = static_cast<float>(c.gray) / 255 * 0.6f;
  if (c.color[3]) {
    const float b = static_cast<float>(c.color[3]) / 255, all = b + a * (1 - b);
    for (int k = 0; k < 3; ++k) rgb[k] = (static_cast<float>(c.color[k]) * b + rgb[k] * a * (1 - b)) / all;
    a = all;
  }
  auto u8 = [](float v) { return static_cast<uint32_t>(std::clamp(v + 0.5f, 0.0f, 255.0f)); };
  return u8(rgb[0]) << 24 | u8(rgb[1]) << 16 | u8(rgb[2]) << 8 | u8(a * 255);
}

// The tone's light (sign 1) or its shade (-1), under the colour.
uint32_t tone_of(const FxCell& c, int sign) {
  uint32_t rgb = 0;
  for (int t : c.tone) rgb = rgb << 8 | static_cast<uint32_t>(std::clamp(t * sign, 0, 255) * (255 - c.color[3]) / 255);
  return rgb;
}
}  // namespace

bool FxPlayer::start(const FxPack& pack, int anim, int user, int target, bool swapped, const FxPoint place[kPlaces]) {
  stop();
  sprites_.clear();
  sounds_.clear();
  if (user < -1 || user >= kPlaces || target < -1 || target >= kPlaces || !pack.load(anim, &anim_) || !anim_.frames()) return false;
  role_[0] = swapped ? target : user;
  role_[1] = swapped ? user : target;
  cry_ = user;
  tick_ = 0;
  for (int i = 0; i < 2; ++i) {
    home_[i] = place[i];
    planes_[i] = old_[i] = FxPlane();
    place_[i] = role_[i] >= 0 ? place[role_[i]] : role_[1 - i] >= 0 ? place[role_[1 - i]] : place[i];
  }
  playing_ = true;
  return true;
}

bool FxPlayer::step() {
  sounds_.clear();
  if (!playing_) return false;
  const int frame = tick_ / kTicks;
  if (frame >= anim_.frames()) {
    stop();
    return false;
  }
  if (tick_++ % kTicks == 0) {
    show(frame);
    time(frame);
  }
  return true;
}

void FxPlayer::show(int frame) {
  sprites_.clear();
  for (int i = 0; i < anim_.cells(frame); ++i) {
    const FxCell c = anim_.cell(frame, i);
    FxSprite s;
    s.pattern = c.pattern;
    if (c.pattern == kFxUser || c.pattern == kFxTarget) {
      s.battler = role_[c.pattern == kFxUser ? 0 : 1];
      if (s.battler < 0) continue;
    }
    if (c.slot < 2 && role_[c.slot] < 0) continue;
    const float x = c.x, y = c.y;
    // Half the PC's pixels from a Pokémon that is somewhere else here.
    auto line = [&](const FxPoint& from, const FxPoint& to) {
      s.x = from.x + (x - kUserX) / (kTargetX - kUserX) * (to.x - from.x);
      s.y = from.y + (y - kUserY) / (kTargetY - kUserY) * (to.y - from.y);
    };
    s.mirror = c.mirror != 0;
    if (c.focus == 1) {
      if (role_[1] < 0) continue;
      s.x = place_[1].x + (x - kTargetX) / 2, s.y = place_[1].y + (y - kTargetY) / 2;
    } else if (c.focus == 2) {
      if (role_[0] < 0) continue;
      s.x = place_[0].x + (x - kUserX) / 2, s.y = place_[0].y + (y - kUserY) / 2;
    } else if (c.focus == 3) {
      line(place_[0], place_[1]);
      if (s.battler < 0 && place_[0].x > place_[1].x) s.mirror = !s.mirror;
    } else {
      line(home_[0], home_[1]);
    }
    s.zoom_x = static_cast<float>(c.zoom_x) / 100, s.zoom_y = static_cast<float>(c.zoom_y) / 100;
    s.angle = c.angle;
    s.opacity = c.opacity, s.blend = c.blend;
    s.tint = tint_of(c);
    s.light = tone_of(c, 1), s.shade = tone_of(c, -1);
    auto z_of = [&](int role) { return role_[role] & 1 ? kFoeZ : kMineZ; };
    const int focus = c.focus == 1 ? 1 : c.focus == 2 ? 0 : -1;
    if (c.slot < 2) s.z = z_of(c.slot);
    else if (c.priority == 0) s.z = 10;
    else if (c.priority == 2) s.z = focus < 0 ? 20 : z_of(focus) - 1;
    else if (c.priority == 3) s.z = focus < 0 ? 80 : z_of(focus) + 1;
    else s.z = 80;
    // The user and the target are one Pokémon: it is where the second says.
    if (c.slot == 1 && role_[0] == role_[1])
      sprites_.erase(std::remove_if(sprites_.begin(), sprites_.end(), [](const FxSprite& o) { return o.z == kFoeZ || o.z == kMineZ; }), sprites_.end());
    if (s.opacity > 0) sprites_.push_back(s);
  }
  std::stable_sort(sprites_.begin(), sprites_.end(), [](const FxSprite& a, const FxSprite& b) { return a.z < b.z; });
}

void FxPlayer::time(int frame) {
  const int n = anim_.timings();
  for (int i = 0; i < n; ++i) {
    const FxTiming t = anim_.timing(i);
    if (t.frame != frame) continue;
    if (t.type == 0) {
      sounds_.push_back({t.sound, t.volume, t.pitch});
    } else if (t.type == 1 || t.type == 3) {
      FxPlane& p = planes_[t.type / 2];
      p = FxPlane();
      p.picture = t.picture;
      p.opacity = t.opacity;
      for (int k = 0; k < 4; ++k) p.color[k] = t.color[k];
      if (t.picture != kNoFx) p.ox = -static_cast<float>(t.bg_x), p.oy = -static_cast<float>(t.bg_y);
    } else if (t.type == 2 || t.type == 4) {
      old_[t.type / 2 - 1] = planes_[t.type / 2 - 1];
    }
  }
  for (int i = 0; i < n; ++i) {
    const FxTiming t = anim_.timing(i);
    if ((t.type != 2 && t.type != 4) || !t.duration || frame < t.frame || frame > t.frame + t.duration) continue;
    FxPlane& p = planes_[t.type / 2 - 1];
    const FxPlane& o = old_[t.type / 2 - 1];
    const float part = static_cast<float>(frame - t.frame) / t.duration;
    for (int k = 0; k < 4; ++k) p.color[k] = t.set & 1 << k ? o.color[k] + (t.color[k] - o.color[k]) * part : o.color[k];
    if (t.set & 16) p.opacity = o.opacity + (t.opacity - o.opacity) * part;
    if (t.set & 32) p.ox = o.ox - (static_cast<float>(t.bg_x) - o.ox) * part;
    if (t.set & 64) p.oy = o.oy - (static_cast<float>(t.bg_y) - o.oy) * part;
  }
}

}  // namespace pif::battle
