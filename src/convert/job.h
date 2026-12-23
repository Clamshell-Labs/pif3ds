#pragma once
// The whole conversion as one job: every pack the runtime reads, from the
// player's game files, with progress and cancel. Shared by the host CLI
// (tools/convert) and the 3DS setup screen (src/app/setup.cpp).
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "convert/game_files.h"

namespace pif::convert {

// Bump when any converter output changes, so packs from an older app version
// are made again (convert.stamp records it).
constexpr int kConverterVersion = 33;

// Bump when the sprite converter's own output changes for the same species
// (sprite_export.cpp, png). Otherwise a newer app copies the sprites it already
// has, the slowest part by far, and only makes the new ones (sprites.stamp).
constexpr int kSpriteVersion = 1;

// The maps whose story the port covers. Every map of the game is converted;
// these decide which trainers and sounds are.
extern const std::vector<int> kStoryMaps;

struct JobOptions {
  std::vector<int> maps;     // map packs to write; empty = every map of the game
  std::vector<int> story;    // empty = kStoryMaps (or `maps` when that is given)
  std::vector<int> species;  // empty = all of them
  std::string out_dir;
  std::string logo;          // PNG path for the launch logo; empty = the game's own
  bool sprites = true, audio = true, ui = true;
  bool reuse_sprites = true;  // from out_dir's mons.pak, when sprites.stamp matches
  bool resume = false;        // a cancelled run's sprites are kept and gone on from (mons.journal)
};

class ConvertJob {
 public:
  ConvertJob(GameFiles& files, JobOptions opt) : files_(files), opt_(std::move(opt)) {}
  // Writes every pack into out_dir, then convert.stamp. False with error() set.
  bool run();

  // Called with the current step's name and overall progress; return false to cancel.
  std::function<bool(const std::string& step, int done, int total)> progress;
  // One line per finished step (for convert.log / stderr).
  std::function<void(const std::string& line)> log;

  const std::string& error() const { return error_; }

  // What convert.stamp holds for these game files and this app: changes when
  // either does. Cheap (sizes and version strings, no hashing of big files).
  static std::string fingerprint(const GameFiles& files);
  static std::string stamp_path(const std::string& out_dir) { return out_dir + "/convert.stamp"; }
  // True if out_dir's stamp matches the files (the packs are current).
  static bool up_to_date(const GameFiles& files, const std::string& out_dir);

 private:
  bool step(const std::string& name);
  void say(const std::string& line) {
    if (log) log(line);
  }

  GameFiles& files_;
  JobOptions opt_;
  std::string error_;
  int done_ = 0, total_ = 0;
};

}  // namespace pif::convert
