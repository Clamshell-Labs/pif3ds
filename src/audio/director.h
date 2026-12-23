#pragma once
#include <cstdint>

#include "audio/pack.h"

// What plays when (D-058), independent of how: the 3DS backend streams Ogg
// Vorbis through ndsp, tests record the calls. Follows RPG Maker XP's
// Game_System: one BGM that continues across maps with the same track, MEs
// that pause the BGM and resume it afterwards, memorize/restore around
// battles, and SEs that just play.
namespace pif::audio {

class Backend {
 public:
  virtual ~Backend() = default;
  // Music: one looping stream. volume 0..100 (already scaled by the options).
  virtual void music_play(const Sound& s, int volume, int pitch) = 0;
  virtual void music_stop(int fade_frames) = 0;
  virtual void music_pause(bool paused) = 0;
  virtual void music_volume(int volume) = 0;
  // ME: plays once.
  virtual void jingle_play(const Sound& s, int volume, int pitch) = 0;
  virtual void jingle_stop() = 0;
  virtual bool jingle_playing() const = 0;
  virtual void se_play(const Sound& s, int volume, int pitch) = 0;
  virtual void se_stop() {}
  virtual void update() {}  // once a frame, on the main thread
};

struct Track {
  uint32_t key = 0;  // 0 = silence
  int volume = 100;
  int pitch = 100;
};

class Director {
 public:
  void attach(const AudioPack* pack, Backend* backend) {
    pack_ = pack;
    backend_ = backend;
  }
  bool active() const { return pack_ && backend_ && pack_->is_open(); }
  // Options: 0..10 each.
  void set_volumes(int music, int se);

  // $game_system.bgm_play: the same track keeps playing (only its volume
  // changes); key 0 stops the music.
  void play_bgm(uint32_t key, int volume = 100, int pitch = 100);
  void fade_bgm(int frames);
  void stop_bgm() { fade_bgm(0); }
  void memorize() { memorized_ = bgm_; }
  void restore() { play_bgm(memorized_.key, memorized_.volume, memorized_.pitch); }
  void play_me(uint32_t key, int volume = 100, int pitch = 100);
  void stop_me();
  void play_se(uint32_t key, int volume = 80, int pitch = 100);
  void play_default_se(Default d, int volume = 80) { if (pack_) play_se(pack_->default_key(d), volume); }
  void play_default_me(Default d) { if (pack_) play_me(pack_->default_key(d)); }
  void play_cry(int species, int pitch = 100) { play_se(cry_key(species), 90, pitch); }

  // Game_Map#autoplay after a transfer; a map without autoplay keeps the music.
  void enter_map(int map_id);
  // pbBattleAnimation: the battle music replaces the map's until battle_end().
  void battle_start(uint32_t key);
  void battle_music(uint32_t key) { play_bgm(key); }  // the victory theme
  void battle_end();

  void update();
  const Track& bgm() const { return bgm_; }
  bool me_playing() const { return me_active_; }

 private:
  int scaled(int track_volume, bool music) const;

  const AudioPack* pack_ = nullptr;
  Backend* backend_ = nullptr;
  Track bgm_, memorized_, before_battle_;
  bool in_battle_ = false;
  bool me_active_ = false;
  int music_level_ = 8, se_level_ = 8;
};

}  // namespace pif::audio
