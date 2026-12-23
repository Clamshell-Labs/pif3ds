#pragma once
#include <cstdint>

#include "core/pack.h"
#include "world/game_state.h"
#include "world/script.h"

namespace pif::world {

// RMXP event triggers.
enum Trigger : uint8_t { kActionButton = 0, kPlayerTouch = 1, kEventTouch = 2, kAutorun = 3, kParallel = 4 };

constexpr uint8_t kCondSwitch1 = 1, kCondSwitch2 = 2, kCondVariable = 4, kCondSelf = 8;

constexpr uint8_t kPageWalkAnime = 1, kPageStepAnime = 2, kPageDirectionFix = 4, kPageThrough = 8,
                  kPageAlwaysOnTop = 16, kPageDoor = 32, kPageNamedGraphic = 64;
// kPageDoor: a building door (D-059). kPageNamedGraphic: the page names a
// character graphic, which makes the event solid in RMXP even when the file
// is missing (IF's "doors4"), so a missing sheet doesn't let the player walk in.

// Answers switch queries, including "s:" script switches (World).
class SwitchSource {
 public:
  virtual ~SwitchSource() = default;
  virtual bool switch_value(int id, int map_id, int event_id) = 0;
};

constexpr uint16_t kNoSheet = 0xFFFF;

struct EventPage {
  uint8_t cond;
  uint8_t self_ch;
  uint16_t switch1, switch2, variable_id, variable_value;
  uint16_t sheet;  // character atlas sheet, or kNoSheet
  uint16_t tile;   // local tile index for tile graphics, or 0xFFFF
  uint8_t dir, pattern, opacity, trigger, move_type, move_speed, move_freq, flags;
};

struct EventInfo {
  uint16_t id;
  int16_t x, y;
  uint16_t first_page, page_count;
  // From the event's name: "Trainer(n)" sees n tiles ahead, "Counter(n)"
  // (kSightCounter set) n tiles without the line-of-sight test. 0 = neither.
  uint8_t sight;
};
constexpr uint8_t kSightCounter = 0x80;

// Zero-copy view of a map pack's "EVNT" and "ESCR" records.
class EventTable {
 public:
  // A pack without EVNT loads as empty. tile_count bounds tile graphics,
  // sheet_count bounds character sheets.
  bool load(const PackView& pack, uint16_t tile_count, int sheet_count);

  int count() const { return count_; }
  EventInfo event(int i) const;
  EventPage page(int index) const;  // global page index

  // Game_Event#refresh: the last page whose conditions hold, or -1.
  // switches answers switch conditions when given (script switches).
  int active_page(int i, int map_id, const GameState& gs, SwitchSource* switches = nullptr) const;

  // The page's command list and its autonomous move route (move type 3).
  Script script(int page) const;
  const uint8_t* route(int page, size_t* size) const;

 private:
  const uint8_t* events_ = nullptr;
  const uint8_t* pages_ = nullptr;
  PackRecord escr_;
  int count_ = 0;
  int page_count_ = 0;
};

}  // namespace pif::world
