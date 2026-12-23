#pragma once
// The player's game as the converter sees it (twin of the exporter's
// GameSource): files, the decoded GameData/RMXP Marshal files (cached),
// literals from the scripts, and helpers for Ruby-like value access.
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "convert/game_files.h"
#include "convert/marshal.h"
#include "convert/png.h"
#include "convert/ruby_literal.h"

namespace pif::convert {

class Game {
 public:
  explicit Game(GameFiles& files) : files_(files) {}
  bool open();  // reads the XOR key and the script literals
  GameFiles& files() { return files_; }

  // Data/<rel> decoded; nullptr if missing or unreadable (error() says which).
  const Marshal* load(const std::string& rel);
  const Marshal* map(int id);  // Data/MapNNN.rxdata; valid until the map after next is asked for
  // A map's width and height without keeping it decoded; false if missing or 0.
  bool map_size(int id, int64_t* w, int64_t* h);
  int64_t map_tileset(int id);  // tileset id, 0 if the map is missing
  bool exists(const std::string& rel) const { return files_.exists(rel); }

  // Like script_constant; nullptr where Ruby raises.
  const RValue* constant(const std::string& name) const { return literals_.constant(name); }
  bool table(const std::string& name, bool lenient, std::vector<RValue>* rows) const {
    return literals_.table(name, lenient, rows);
  }
  const std::string& error() const { return error_; }

  // Graphics/<dir>/<name>.png (case-insensitive, like RGSS on Windows).
  bool image(const std::string& dir, const std::string& name, Image* out) const;
  // Graphics/Tilesets/<name>.png at half size (16 px tiles); nullptr if missing.
  // Only the last one is kept, so convert maps grouped by tileset: 6.9.5's
  // Outdoor sheet is 256 x 43,808 px and takes longer to decode than a map.
  const Image* tileset_sheet(const std::string& name);
  // Data/Scripts/**/*.rb, sorted by path like Dir.glob(...).sort.
  const std::vector<std::string>& scripts();
  std::string read_text(const std::string& rel) const;  // "" if missing
  std::string sprite_credits_path() const;
  // Drops decoded .dat files and maps; later load()/map() calls decode them again.
  void release_caches() {
    docs_.clear();
    recent_maps_.clear();
    sheet_ = Image{};
    sheet_name_.clear();
  }

 private:
  std::vector<std::string> scripts_;
  struct Doc {
    std::vector<uint8_t> buf;
    Marshal m;
    bool ok = false;
  };
  GameFiles& files_;
  std::vector<uint8_t> key_;
  ScriptLiterals literals_;
  std::map<std::string, std::unique_ptr<Doc>> docs_;
  std::vector<std::string> recent_maps_;
  std::map<int, std::pair<int64_t, int64_t>> map_sizes_;
  std::map<int, int64_t> map_tilesets_;
  Image sheet_;
  std::string sheet_name_;
  std::string error_;
};

// Ruby semantics on Marshal nodes.
bool truthy(const MNode& n);        // not nil and not false
int64_t to_i(const MNode& n);       // Integer#to_i, Float#to_i, String#to_i, nil.to_i
std::string to_s(const Marshal& m, const MNode& n);  // #to_s (Array/Hash as #inspect)
bool sym_is(const MNode& n, const char* s);

// Ruby String#scrub on bytes taken as UTF-8: invalid sequences become U+FFFD.
std::string scrub_utf8(const std::string& s);

// An artist as the game shows them: the Discord "#1234" tag and spaces cut.
std::string credit_name(std::string artist);

// Little-endian byte building (Array#pack "C v V c l<").
struct Bytes {
  std::vector<uint8_t> b;
  Bytes& u8(int64_t v) { b.push_back(static_cast<uint8_t>(v)); return *this; }
  Bytes& u16(int64_t v) { u8(v); return u8(v >> 8); }
  Bytes& u32(int64_t v) { u16(v); return u16(v >> 16); }
  Bytes& raw(const std::vector<uint8_t>& o) { b.insert(b.end(), o.begin(), o.end()); return *this; }
  Bytes& raw(const std::string& o) { b.insert(b.end(), o.begin(), o.end()); return *this; }
  size_t size() const { return b.size(); }
};

// NUL-terminated UTF-8 strings after a record's fixed part (exporter StringTable).
class StringTable {
 public:
  explicit StringTable(size_t base) : base_(base) {}
  uint32_t add(const std::string& s);
  const std::vector<uint8_t>& bytes() const { return bytes_; }

 private:
  size_t base_;
  std::vector<uint8_t> bytes_;
  std::map<std::string, uint32_t> index_;
};

inline int64_t clamp(int64_t v, int64_t lo, int64_t hi) { return v < lo ? lo : v > hi ? hi : v; }

}  // namespace pif::convert
