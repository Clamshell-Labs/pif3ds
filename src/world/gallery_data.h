#pragma once
// GALR in data.pak: the sprite artists and how complete each species is.
#include <cstdint>

#include "core/pack.h"

namespace pif::world {

class GalleryData {
 public:
  static constexpr int kTop = 5, kLine = 10;
  struct Artist {
    const char *name = "", *favourite = "";  // the species most of their sprites show
    int sprites = 0, favourite_id = 0, favourite_sprites = 0;
  };
  struct Top {  // who drew most of it
    const char* name[kTop] = {};
    int sprites[kTop] = {};
  };
  struct Species {
    const char* name = "";
    int sprites = 0;  // fusions with a drawing, out of 2 * all species
    Top top;
  };
  struct Flag {
    const char* name = "";
    int line[kLine] = {};  // the evolution line
    int count = 0;
    Top top;
  };

  void load(const PackRecord& r);
  int artists() const { return artists_; }  // most sprites first
  int species_count() const { return species_; }
  int flags() const { return flags_; }
  int drawn() const { return drawn_; }  // Pokemon and fusions with a drawing
  bool artist(int i, Artist* out) const;
  bool species(int id, Species* out) const;
  bool flag(int i, Flag* out) const;
  int find_artist(const char* name) const;  // exact, or -1

 private:
  const char* text(uint32_t off) const;
  void top(const uint8_t* p, Top* out) const;
  PackRecord rec_;
  int artists_ = 0, species_ = 0, flags_ = 0, drawn_ = 0;
};

}  // namespace pif::world
