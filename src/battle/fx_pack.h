#pragma once
#include <cstdint>
#include <cstdio>
#include <vector>

// The game's battle art from battle.pak (docs/FORMATS.md): backgrounds, and
// what moves look like. The tables stay in memory (about 60 KB); an animation
// and its pictures are read from the file when it plays.
namespace pif::battle {

constexpr int kNoFx = 0xFFFF;

// One picture of a frame (a "cel"), as the game's editor saved it.
struct FxCell {
  int16_t x, y, zoom_x, zoom_y, angle;  // PC pixels, percent, degrees
  uint8_t slot;       // 0 is the user's own picture, 1 the target's
  uint8_t pattern;    // cell of the sheet; kFxUser, kFxTarget: a Pokémon
  uint8_t opacity;
  uint8_t mirror, blend, priority, focus;
  uint8_t color[4];   // blended over it, by the last
  int16_t tone[3];    // added to it
  uint8_t gray;
};
constexpr uint8_t kFxUser = 255, kFxTarget = 254;

struct FxTiming {
  uint8_t frame, type, volume, pitch;
  uint32_t sound;      // 0 = the user's cry
  int picture;         // kNoFx = none: a plain colour
  int bg_x, bg_y;
  uint8_t duration;
  uint8_t set;         // which of these it says: colour (4 bits), opacity, x, y
  uint8_t color[4];
  uint8_t opacity;
};

class FxAnim {
 public:
  int sheet() const;
  int frames() const { return data_.size() > 3 ? data_[2] : 0; }
  int timings() const { return data_.size() > 3 ? data_[3] : 0; }
  int cells(int frame) const { return start(frame + 1) - start(frame); }
  FxTiming timing(int i) const;
  FxCell cell(int frame, int i) const;

 private:
  friend class FxPack;
  bool check() const;
  int start(int frame) const;
  std::vector<uint8_t> data_;
};

struct FxPicture {
  uint32_t offset = 0, packed = 0;
  int tex_w = 0, tex_h = 0, w = 0, h = 0;
  bool alpha = false;  // RGBA8; otherwise RGB565
  uint32_t bytes() const { return static_cast<uint32_t>(tex_w * tex_h * (alpha ? 4 : 2)); }
};

struct FxCut {  // where a cell's visible part is in its 96x96 square and in the sheet's texture
  uint8_t pattern, ox, oy, w, h;
  uint16_t x, y;
};

class FxPack {
 public:
  FxPack() = default;
  FxPack(const FxPack&) = delete;
  FxPack& operator=(const FxPack&) = delete;
  ~FxPack() { close(); }
  bool open(const char* path);
  void close();
  bool is_open() const { return file_ != nullptr; }

  // The animation of a move (pbFindMoveAnimation), kNoFx if none. swapped: it
  // was drawn for a foe's move, with the target where the user normally is.
  int move(uint32_t hash, bool foe_uses_it, int hit, bool* swapped) const;
  int common(uint32_t name) const;
  bool load(int anim, FxAnim* out) const;

  bool picture(int id, FxPicture* out) const;
  // A picture's texture, ready for the GPU; dst holds bytes().
  bool pixels(const FxPicture& p, void* dst) const;
  // A sheet's picture and cells; -1 if there is no such sheet.
  int sheet(int id, std::vector<FxCut>* cuts) const;

  // time: 0 day, 1 evening, 2 night. terrain: number of the tag underfoot.
  void backdrop(int map, bool surfing, int terrain, int time, int* back, int* base) const;

 private:
  bool read_at(uint32_t off, void* dst, size_t size) const;
  std::FILE* file_ = nullptr;
  uint32_t data_off_ = 0, data_size_ = 0;
  std::vector<uint8_t> pictures_, sheets_, cells_, index_, moves_, common_, maps_, env_;
};

}  // namespace pif::battle
