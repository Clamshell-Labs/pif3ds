#pragma once
// mons.pak: one 96x96 battler per species in scope and per ordered fusion pair,
// then every other drawing of each (D-101), as indexed pixels + palette,
// zlib-compressed. The main ones match tools/exporter/lib/pif/sprite_export.rb
// (same picks, same bytes); the alternates are only made here.
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "convert/game.h"
#include "convert/mon_export.h"
#include "convert/pack_writer.h"

namespace pif::convert {

class SpriteExport {
 public:
  // heads: the species whose sheets are read; empty = scope.
  SpriteExport(Game& game, std::vector<int> scope, std::vector<int> heads = {});
  ~SpriteExport() { close_files(); }
  // Closes the scratch file and the journal, once the pack is written.
  void close_files();
  // Adds the MIDX/MDAT/MAUT records. Sprite blobs are written to scratch_path
  // as they're made and streamed from there when the pack is written, so keep
  // this object alive until then.
  bool build(PackWriter* out, const std::string& scratch_path);
  // An earlier mons.pak made from the same game files by the same code (empty =
  // none): sprites it already has are copied instead of decoded again.
  std::string previous;
  // Keeps a journal of the finished heads next to the scratch file (empty =
  // none), so that a run that was cancelled or lost power goes on from there if
  // the journal was made for the same `source` (convert.stamp's idea).
  std::string journal, source;
  // Called per head (done, total); return false to cancel.
  std::function<bool(int, int)> progress;

  struct Report {
    int sprites = 0, custom = 0, autogen = 0, base = 0, alternates = 0, credited = 0, artists = 0, reused = 0;
    int resumed = 0;  // heads taken from the journal
    size_t bytes = 0;
  } report;

  // 96x96 RGBA as a mons.pak blob, in at most 255 colours.
  static bool encode(const std::vector<uint8_t>& rgba, uint8_t* ncolors, std::vector<uint8_t>* blob);

 private:
  enum Source : uint8_t { kCustom = 0, kAutogen = 1, kBase = 2 };
  struct Entry {
    uint32_t key = 0;     // head << 16 | body; body 0 = unfused
    uint32_t offset = 0;  // in the scratch file, and so in MDAT
    uint32_t size = 0;
    uint8_t source = 0;
    uint8_t ncolors = 0;
    uint8_t letter = 0;  // sprite_letter() of the drawing
    uint8_t alternate = 0;
  };
  // A drawing the game lists: 25.6b.png or 25b.png.
  struct Drawing {
    uint32_t key;
    uint8_t letter;
    uint8_t status;   // kNoRow, ...: what Sprite Credits says
    uint16_t artist;  // 1-based into names_, 0 = none
  };
  struct Made {
    std::vector<uint8_t> blob;
    uint8_t ncolors = 0;
  };
  struct Old {
    uint32_t key, offset, size;
    uint8_t source, ncolors, letter;
  };

  void load_index();
  void load_previous();
  void load_journal(std::vector<Entry>* entries, size_t* heads_done);
  bool write_journal(int head, const std::vector<Entry>& entries, size_t from);
  static const Old* find_old(const std::vector<Old>& in, uint32_t key, uint8_t letter);
  std::vector<Drawing>::iterator first_drawing(uint32_t key);
  const Drawing* find_drawing(uint32_t key, uint8_t letter);
  // The letter of the custom sprite to show; false = none (use autogen).
  bool custom_letter(int head, int body, uint8_t* letter);
  // Decodes a sheet a band at a time and hands out the cells asked for that
  // aren't blank, as mons.pak blobs.
  bool read_cells(const std::string& rel, int cols, const std::vector<int>& want,
                  const std::function<void(int, Made&&)>& cell);
  // One head's sprites into the scratch file and *entries.
  bool build_head(int head, std::vector<Entry>* entries);
  bool put(uint32_t key, Source src, uint8_t letter, bool alternate, const Made& made, std::vector<Entry>* entries);
  bool copy(const Old& o, uint8_t letter, bool alternate, std::vector<Entry>* entries);
  // A three-way fusion's own picture (3x pixels), as 96x96 RGBA; empty = none.
  std::vector<uint8_t> triple_art(int species);

  Game& game_;
  std::vector<int> scope_, heads_, triples_;
  std::vector<Drawing> drawings_;  // sorted by key, letter
  std::vector<std::string> names_;
  std::FILE* scratch_ = nullptr;
  std::FILE* journal_ = nullptr;
  std::FILE* old_file_ = nullptr;
  std::vector<Old> old_, old_alts_;  // sorted by key, letter
  std::string scratch_path_;
  uint64_t dat_size_ = 0;
};

// "" = 0, "a" = 1 ... "z" = 26, "aa" = 27, as BaseSpriteExtracter numbers its
// cells. -1 past 253: a saved pick is letter + 1 in one byte.
int sprite_letter(const std::string& letters);
std::string sprite_letters(int letter);

}  // namespace pif::convert
