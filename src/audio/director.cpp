#include "audio/director.h"

namespace pif::audio {

int Director::scaled(int track_volume, bool music) const {
  const int level = music ? music_level_ : se_level_;
  int v = track_volume * level / 10;
  return v < 0 ? 0 : (v > 100 ? 100 : v);
}

void Director::set_volumes(int music, int se) {
  music_level_ = music < 0 ? 0 : (music > 10 ? 10 : music);
  se_level_ = se < 0 ? 0 : (se > 10 ? 10 : se);
  if (active() && bgm_.key) backend_->music_volume(scaled(bgm_.volume, true));
  if (active() && bgs_.key) backend_->ambient_volume(scaled(bgs_.volume, false));
}

void Director::play_bgm(uint32_t key, int volume, int pitch) {
  if (!active()) {
    bgm_ = Track{key, volume, pitch};
    return;
  }
  if (key && key == bgm_.key && pitch == bgm_.pitch) {
    if (volume != bgm_.volume) backend_->music_volume(scaled(volume, true));
    bgm_.volume = volume;
    return;
  }
  Sound s;
  if (!key || !pack_->find(key, &s)) {
    if (bgm_.key) backend_->music_stop(0);
    bgm_ = Track{};
    return;
  }
  bgm_ = Track{key, volume, pitch};
  backend_->music_play(s, scaled(volume, true), pitch);
  if (me_active_) backend_->music_pause(true);
}

void Director::fade_bgm(int frames) {
  if (active() && bgm_.key) backend_->music_stop(frames);
  bgm_ = Track{};
}

void Director::play_bgs(uint32_t key, int volume, int pitch) {
  if (in_battle_) {  // waits for its end
    bgs_before_battle_ = Track{key, volume, pitch};
    return;
  }
  if (!active()) return;
  if (key && key == bgs_.key && pitch == bgs_.pitch) {
    if (volume != bgs_.volume) backend_->ambient_volume(scaled(volume, false));
    bgs_.volume = volume;
    return;
  }
  Sound s;
  if (!key || !pack_->find(key, &s)) {
    fade_bgs(0);
    return;
  }
  bgs_ = Track{key, volume, pitch};
  backend_->ambient_play(s, scaled(volume, false), pitch);
}

void Director::fade_bgs(int frames) {
  if (active() && bgs_.key) backend_->ambient_stop(frames);
  bgs_ = bgs_before_battle_ = Track{};
}

void Director::play_me(uint32_t key, int volume, int pitch) {
  if (!active()) return;
  Sound s;
  if (!key || !pack_->find(key, &s)) return;
  if (bgm_.key && !me_active_) backend_->music_pause(true);
  backend_->jingle_play(s, scaled(volume, true), pitch);
  me_active_ = true;
}

void Director::stop_me() {
  if (!active() || !me_active_) return;
  backend_->jingle_stop();
  me_active_ = false;
  if (bgm_.key) backend_->music_pause(false);
}

void Director::play_se(uint32_t key, int volume, int pitch) {
  if (!active()) return;
  Sound s;
  if (!key || !pack_->find(key, &s)) return;
  backend_->se_play(s, scaled(volume, false), pitch);
}

void Director::enter_map(int map_id) {
  if (!pack_) return;
  MapMusic m;
  if (pack_->map_ambience(map_id, &m) && m.autoplay) play_bgs(m.key, m.volume, m.pitch);
  if (!pack_->map_music(map_id, &m) || !m.autoplay) return;
  if (in_battle_) {
    before_battle_ = Track{m.key, m.volume, m.pitch};
    return;
  }
  play_bgm(m.key, m.volume, m.pitch);
}

void Director::battle_start(uint32_t key) {
  if (!in_battle_) {
    before_battle_ = bgm_;
    const Track quiet = bgs_;
    fade_bgs(0);
    bgs_before_battle_ = quiet;
  }
  in_battle_ = true;
  stop_me();
  play_bgm(key);
}

void Director::battle_end() {
  if (!in_battle_) return;
  in_battle_ = false;
  stop_me();
  play_bgm(before_battle_.key, before_battle_.volume, before_battle_.pitch);
  play_bgs(bgs_before_battle_.key, bgs_before_battle_.volume, bgs_before_battle_.pitch);
}

void Director::update() {
  if (!active()) return;
  backend_->update();
  if (me_active_ && !backend_->jingle_playing()) {
    me_active_ = false;
    if (bgm_.key) backend_->music_pause(false);
  }
}

}  // namespace pif::audio
