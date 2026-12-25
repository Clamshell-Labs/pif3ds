#pragma once
#include <cstdint>
#include <cstdio>

#include "core/arena.h"

// audio.pak (docs/FORMATS.md): the music and sounds of the exported scope as
// Ogg Vorbis, plus the tables that say what plays where (D-058). Only the
// tables stay in memory; the streams are read from the file while playing.
namespace pif::audio {

enum class Cat : uint8_t { Bgm = 0, Me = 1, Se = 2, Cry = 3, Bgs = 4 };

// How a sound's bytes are stored (AIDX byte 13). Packs from the PC exporter
// hold Ogg Vorbis only; the converter copies the game's own files (C3).
enum class Codec : uint8_t { Vorbis = 0, Mp3 = 1, Wav = 2 };

// The ADEF slots, in the exporter's AudioExport::DEFAULTS order.
enum class Default : uint8_t {
  WildBgm,
  TrainerBgm,
  WildVictory,
  TrainerVictory,
  LeaderVictory,
  CaptureMe,
  EvolutionBgm,
  EvolutionMe,
  CursorSe,
  DecisionSe,
  CancelSe,
  BuzzerSe,
  SaveSe,
  HealMe,
  ItemMe,
  TitleBgm,    // $data_system.title_bgm (D-061)
  CreditsBgm,  // Scene_Credits::BGM
  SurfBgm,     // metadata surf_BGM, bicycle_BGM
  BikeBgm,
  Count
};

// FNV-1a of "<cat>/<name>": the name without directories or extension, ASCII
// lower-cased. "../../Audio/ME/wild-victory.ogg" as an ME is "me/wild-victory".
uint32_t sound_key(Cat cat, const char* name);
uint32_t cry_key(int species);

struct Sound {
  uint32_t key = 0;
  uint32_t offset = 0;  // absolute, in the pack file
  uint32_t size = 0;
  Cat cat = Cat::Bgm;
  Codec codec = Codec::Vorbis;
};

struct MapMusic {
  uint32_t key = 0;  // 0: the map plays no music of its own
  bool autoplay = false;
  int volume = 100;
  int pitch = 100;
};

class AudioPack {
 public:
  enum class Error { None, Missing, BadHeader, NoIndex, NoMemory };

  // Reads the header and tables into arena. The file is reopened by each
  // stream, so nothing stays open here.
  Error open(const char* path, Arena& arena);
  bool is_open() const { return count_ > 0; }
  int count() const { return count_; }
  const char* path() const { return path_; }

  bool find(uint32_t key, Sound* out) const;
  bool map_music(int map_id, MapMusic* out) const;
  // The background sound of a map that starts one (or, key 0, silences it).
  bool map_ambience(int map_id, MapMusic* out) const { return map_track(ambience_, ambience_count_, map_id, out); }
  uint32_t trainer_music(uint32_t trainer_type_hash) const;  // 0 = none
  uint32_t default_key(Default d) const;

 private:
  static bool map_track(const uint8_t* table, int count, int map_id, MapMusic* out);
  char path_[160] = {};
  const uint8_t* index_ = nullptr;
  int count_ = 0;
  uint32_t data_off_ = 0;
  const uint8_t* maps_ = nullptr;
  int map_count_ = 0;
  const uint8_t* ambience_ = nullptr;  // packs from before converter version 36 have none
  int ambience_count_ = 0;
  const uint8_t* trainers_ = nullptr;
  int trainer_count_ = 0;
  uint32_t defaults_[static_cast<int>(Default::Count)] = {};
};

}  // namespace pif::audio
