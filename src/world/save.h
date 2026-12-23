#pragma once
#include <cstddef>
#include <cstdint>

#include "world/game_state.h"

// The save file (docs/FORMATS.md, D-047): a versioned header with a CRC-32 of
// the payload, then tagged sections (fourcc + size) so later versions can add
// sections and older readers skip them. Written atomically by the platform
// (write to a temporary file, keep the previous save as a backup, rename).
namespace pif::world {

constexpr uint16_t kSaveVersion = 1;
constexpr size_t kSaveMaxBytes = 512 * 1024;  // 1,200 boxed Pokémon are about 130 KB of it

// Where the player stands (Game_Player at save time).
struct SaveSpot {
  int map_id = 0, x = 0, y = 0, dir = 2;
  char map_name[48] = {};  // for the Continue card
};

enum class SaveError : uint8_t { None, Short, Magic, Version, Checksum, Corrupt };
const char* save_error_text(SaveError e);

// Returns the byte count written, 0 if it does not fit.
size_t encode_save(const GameState& gs, const SaveSpot& spot, uint8_t* out, size_t cap);
// Fills *gs and *spot only when the whole file checks out.
SaveError decode_save(const uint8_t* data, size_t size, GameState* gs, SaveSpot* spot);

// The save on disk. load_save_file tries path, then path.tmp, then path.bak
// (see platform::write_file_atomic) and takes the first whose CRC checks out;
// *which is 0, 1 or 2 for the one used. buf is scratch of kSaveMaxBytes.
SaveError load_save_file(const char* path, uint8_t* buf, size_t cap, GameState* gs, SaveSpot* spot,
                         int* which = nullptr);
bool write_save_file(const char* path, const GameState& gs, const SaveSpot& spot, uint8_t* buf, size_t cap);

// Save slots (D-061): separate playthroughs, each its own file in dir.
// Slot 0 keeps the single save's old name (game.sav), so an existing save
// shows up as the first slot; the others are game2.sav and game3.sav.
constexpr int kSaveSlots = 3;
// False if slot is out of range or the path does not fit.
bool save_slot_path(const char* dir, int slot, char* out, size_t cap);
// Removes path and its .tmp and .bak copies. True when none is left.
bool delete_save_file(const char* path);

}  // namespace pif::world
