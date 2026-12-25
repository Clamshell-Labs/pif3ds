#pragma once
// audio.pak from the player's own files: the music and sounds the exported
// scope plays, copied as they are (Ogg Vorbis, MP3 or WAV; the runtime decodes
// all three), plus the tables that say what plays where. The C++ twin of
// tools/exporter/lib/pif/audio_export.rb with --audio-raw.
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "convert/bytecode.h"
#include "convert/game.h"
#include "convert/mon_export.h"
#include "convert/pack_writer.h"

namespace pif::convert {

class AudioExport {
 public:
  AudioExport(Game& game, std::vector<int> maps, std::vector<std::string> trainer_types,
              std::vector<std::pair<int, std::string>> species, const AudioRefs& refs)
      : game_(game), maps_(std::move(maps)), trainer_types_(std::move(trainer_types)), species_(std::move(species)),
        refs_(refs) {}

  // Adds the AIDX/AMAP/ABGS/ATRN/ADEF/ADAT records, in pack order (ADAT streams
  // from the game files when the pack is written).
  bool build(PackWriter* out);

  struct Report {
    int tracks = 0;
    size_t bytes = 0;
    std::vector<std::string> missing;
  } report;

  // The runtime's key for a sound (exporter AudioRefs.key).
  static uint32_t key(const std::string& cat, const std::string& name);
  // Ruby's unicode_normalize(:nfc).downcase for the names IF uses (exposed for tests).
  static std::string norm(const std::string& s);

 private:
  struct MapBgm {
    std::string name;  // "" = none
    bool autoplay;
    int64_t volume, pitch;
  };
  // Game-relative path of the file a sound name refers to; "" if none.
  std::string resolve(const std::string& cat, const std::string& name);
  const std::map<std::string, std::string>& dir_index(const std::string& cat);
  std::string title_bgm();
  std::string setting(const std::string& name, const std::string& fallback) const;

  Game& game_;
  std::vector<int> maps_;
  std::vector<std::string> trainer_types_;
  std::vector<std::pair<int, std::string>> species_;
  const AudioRefs& refs_;
  std::map<std::string, std::map<std::string, std::string>> dirs_;
};

}  // namespace pif::convert
