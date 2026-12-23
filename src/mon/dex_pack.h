#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "mon/fusion.h"
#include "mon/pokemon.h"

// The Pokédex's texts from dex.pak (docs/FORMATS.md): about 83,000 entries,
// 18 MB, so they stay in the file and a page reads only its own.
namespace pif::mon {

struct DexText {
  std::string category;  // "Seed": the screen adds "Pokémon"
  std::string entry;
  std::string author;
  int index = 0, count = 1;   // which of the entries written for this drawing
  bool generated = false;     // put together from its halves' own entries
};

class DexPack {
 public:
  ~DexPack() { close(); }
  bool open(const char* path);
  void close();
  bool is_open() const { return file_ != nullptr; }

  // drawings_n picks in `drawings` are the alternates of s (SpritePack); an
  // entry is written for one drawing, and pick 0 takes those of none of them.
  // which: the entry to show, from 0, wrapping. A fusion nobody wrote about
  // gets one as FusedSpecies#get_random_dex_entry makes it, different each time.
  bool text(const Species& s, uint8_t pick, const uint8_t* drawings, int drawings_n, int which, Rng& rng, DexText* out) const;

 private:
  struct Row {
    uint32_t offset;
    uint16_t size;
    uint8_t pick;
  };
  bool read_at(uint32_t off, void* dst, size_t size) const;
  bool find(uint32_t key, std::vector<Row>* out) const;
  // The NUL-terminated strings of a row; false if it can't be read.
  bool strings(const Row& r, std::vector<std::string>* out) const;

  std::FILE* file_ = nullptr;
  uint32_t rows_ = 0, index_off_ = 0, text_off_ = 0, text_size_ = 0;
  std::vector<uint32_t> heads_;  // the key of every 128th row
};

// split_and_combine_text: a up to its first `sep`, then what follows b's.
std::string split_and_combine(const std::string& a, const std::string& b, char sep);

}  // namespace pif::mon
