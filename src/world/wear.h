#pragma once
#include <cstdint>
#include <cstdio>

#include "core/arena.h"
#include "core/image_decode.h"
#include "core/pack.h"
#include "world/look.h"

namespace pif::world {

enum class WearKind : uint8_t { Hat, Hair, Clothes };

// Every hat, hairstyle and piece of clothing (data.pak WEAR), in the game's
// order. Indices count within a kind.
class WearData {
 public:
  struct Item {
    uint32_t id = 0;  // symbol hash of its OutfitIds.rb string
    const char *key = "", *name = "", *description = "";
    int price = 0;
    int looks = 0;  // hair: its colours; others: 1 if it has an overworld picture
  };
  static constexpr int kMaxItems = 1024;  // of all kinds together

  void load(const PackRecord& r);
  int count(WearKind k) const { return counts_[static_cast<int>(k)]; }
  bool get(WearKind k, int i, Item* out) const;
  bool find(WearKind k, uint32_t id, Item* out) const;
  int index_of(WearKind k, uint32_t id) const;  // -1 = unknown
  // tag: symbol hash of the tag in capitals.
  bool has_tag(WearKind k, int i, uint32_t tag) const;

 private:
  const uint8_t* entry(WearKind k, int i) const;
  PackRecord rec_;
  int counts_[3] = {};
  uint32_t tags_ = 0;  // offset of the tag pool
};

// Draws a Look from its layers in wear.pak: body, clothes, hair, hats.
class LookPainter {
 public:
  enum Action : uint8_t { Walk, Run, Bike, Surf, Dive, Portrait };
  static constexpr int kFrame = 40;                 // one frame of a sheet
  static constexpr int kSheet = 4 * kFrame;         // 4 patterns x 4 directions
  static constexpr int kPortrait = 80;              // the trainer from the front
  static constexpr int size(Action a) { return a == Portrait ? kPortrait : kSheet; }

  ~LookPainter() { close(); }
  // Keeps the file open and its index in the arena.
  bool open(const char* path, const WearData* wear, Arena& arena);
  void close();
  bool ok() const { return file_ != nullptr; }
  // Fills out with size(a) x size(a) pixels, r g b a. False without a body.
  bool compose(const Look& look, Action a, uint8_t* out);
  // A hat's own picture, kPortrait wide, for a Pokémon. Good until the next call here.
  const Picture* hat(uint32_t id);
  // Wallpaper n of a PC box, header and all.
  bool wallpaper(int n, Picture* out);

 private:
  static constexpr int kLayers = 4;  // hair and hats are the same in every action
  struct Layer {
    uint32_t name = 0, used = 0;
    int dye = 0;
    Picture pic;
  };
  const Picture* layer(uint32_t name, int dye);
  bool read(uint32_t name, int dye, Picture* out);

  std::FILE* file_ = nullptr;
  const WearData* wear_ = nullptr;
  const uint8_t* index_ = nullptr;
  uint32_t count_ = 0, data_ = 0, data_size_ = 0, clock_ = 0;
  Layer layers_[kLayers];
};

}  // namespace pif::world
