#pragma once
#include <cstddef>
#include <cstdint>

#include "world/cards.h"
#include "world/town_map.h"
#include "world/wear.h"
#include "world/gallery_data.h"
#include "core/pack.h"
#include "core/symbol.h"

namespace pif::world {

// Event bytecode (docs/FORMATS.md "Event bytecode"). Values must match
// tools/exporter/lib/pif/bytecode.rb.
enum class Op : uint8_t {
  End = 0x00, Jmp = 0x01, Jf = 0x02, JfKeep = 0x03, JtKeep = 0x04, Pop = 0x05, Dup = 0x06,
  PushI32 = 0x10, PushStr = 0x11, GetSw = 0x12, GetVar = 0x13, GetSelf = 0x14,
  GetEventId = 0x15, SetSw = 0x16, SetVar = 0x17, GetChar = 0x18, PushBool = 0x19,
  Eq = 0x20, Ne = 0x21, Lt = 0x22, Le = 0x23, Gt = 0x24, Ge = 0x25,
  Add = 0x26, Sub = 0x27, Mul = 0x28, Div = 0x29, Mod = 0x2A, Not = 0x2B, Neg = 0x2C,
  Call = 0x30,
  Text = 0x40, Choices = 0x41, Wait = 0x42, Switches = 0x43, VarOp = 0x44, SelfSw = 0x45,
  Transfer = 0x46, SetEventPos = 0x47, MoveRoute = 0x48, WaitMove = 0x49, Erase = 0x4A,
  CallCommon = 0x4B, Tone = 0x4C, Transparent = 0x4D, Unsupported = 0x4E, ScriptUnsupported = 0x4F,
  PicShow = 0x50, PicMove = 0x51, PicRotate = 0x52, PicErase = 0x53,
  Panorama = 0x54, Fog = 0x55, FogFade = 0x56, FogTone = 0x57,
  Animation = 0x58,
  Scroll = 0x59,
  Flash = 0x5A,
  Shake = 0x5B,
};

constexpr uint8_t kTextKeepOpen = 1;
constexpr uint8_t kPicCentred = 1, kPicVariables = 2;  // PicShow and PicMove: the origin; x and y name variables

// Move route command codes with arguments (others carry none).
constexpr uint8_t kRouteEnd = 0, kRouteJump = 14, kRouteWait = 15, kRouteSwitchOn = 27, kRouteSwitchOff = 28,
                  kRouteSpeed = 29, kRouteFreq = 30, kRouteGraphic = 41, kRouteOpacity = 42,
                  kRouteAnimation = 45;
constexpr uint8_t kRouteRepeat = 1, kRouteSkippable = 2;

// GET_CHAR fields (Control Variables "character" operands, plus 6 = map id).
constexpr uint8_t kCharX = 0, kCharY = 1, kCharDir = 2, kCharScreenX = 3, kCharScreenY = 4, kCharTerrain = 5,
                  kCharMapId = 6;

// Character references: -1 player, 0 this event, n event id.
constexpr int kCharPlayer = -1, kCharThis = 0;

// A self-contained blob: code, move routes, strings. Addresses are offsets
// from base.
struct Script {
  const uint8_t* base = nullptr;
  uint16_t size = 0;
  explicit operator bool() const { return base != nullptr && size > 0; }
  // String at addr (u16 length, bytes, NUL); "" when out of range.
  const char* str(uint16_t addr) const;
};

// Number of bytes in the move route at base + addr (including its 0 terminator).
size_t route_size(const uint8_t* route, size_t avail);

// Length of the instruction at p (avail bytes left), 0 if unknown.
size_t op_size(const uint8_t* p, size_t avail);

using pif::symbol_hash;  // core/symbol.h

// Native calls the runtime implements (see natives.cpp). The data pack's NATV
// record names the exporter's ids; ScriptData maps them onto these.
enum class Native : uint16_t {
#define PIF_NATIVE(id, name) id,
#include "world/natives.inc"
#undef PIF_NATIVE
  Count,
  Unknown = 0xFFFF,
};
const char* native_name(Native n);

// Tables from data.pak used by the interpreter.
class ScriptData {
 public:
  static constexpr int kMaxNatives = 512;

  // Missing records load as empty.
  bool load(const PackView& data);

  // MNAM: "" when the pack has no name for the map.
  const char* map_name(int id) const;
  const PackRecord& animations() const { return anim_; }
  Script common_event(int id) const;
  uint8_t common_trigger(int id) const;
  uint16_t common_switch(int id) const;
  int common_count() const { return ce_count_; }

  // Bytecode for an "s:" switch, or an empty Script.
  Script script_switch(int id) const;
  bool is_script_switch(int id) const { return id > 0 && id < 4096 && (sw_bits_[id >> 3] >> (id & 7) & 1); }

  Native native(int pack_id) const {
    return pack_id >= 0 && pack_id < native_count_ ? natives_[pack_id] : Native::Unknown;
  }

  // Item names by symbol hash; nullptr when unknown.
  const char* item_name(uint32_t hash, bool plural = false) const;
  int item_pocket(uint32_t hash) const;
  int item_total() const { return item_count_; }
  uint32_t item_at(int i) const;  // by its place in ITMN
  // ITMD (older packs have none: empty description, price 0, no uses).
  struct ItemInfo {
    const char* description = "";
    uint32_t price = 0;
    uint8_t pocket = 0, field_use = 0, battle_use = 0, type = 0;
  };
  bool item_info(uint32_t hash, ItemInfo* out) const;
  // QUST, and QSTL for the quest log: a quest by the symbol hash of its id.
  enum QuestKind : uint8_t { kHotelQuest, kFieldQuest, kLegendaryQuest, kRocketQuest, kMainQuest };
  struct QuestInfo {
    const char *name = "", *description = "";
    uint8_t kind = kHotelQuest;
    const char* place = "";
    uint32_t picture = 0;  // the quest giver's sheet in PICT, 4 x 4 frames; 0 = none
    uint8_t frame_w = 0, frame_h = 0;
  };
  bool quest_info(uint32_t id, QuestInfo* out) const;
  // FLWR: the walking sheet of an event that can follow the player.
  struct FollowerSheet {
    uint32_t picture = 0;  // in PICT, 4 x 4 frames
    uint8_t frame_w = 0, frame_h = 0;
  };
  bool follower_sheet(int map, int event, FollowerSheet* out) const;
  const GalleryData& gallery() const { return gallery_; }
  const CardData& cards() const { return cards_; }
  const WearData& wear() const { return wear_; }
  const TownMap& town_map() const { return town_map_; }
  // BTTR: a trainer class by its symbol hash, and the Battle Tower's trainers.
  struct ClassInfo {
    const char* name = "";
    int skill = 0, base_money = 0;
  };
  bool trainer_class(uint32_t hash, ClassInfo* out) const;
  struct FrontierTrainer {
    uint32_t type = 0;
    const char *name = "", *greeting = "...", *lose = "...";
  };
  const PackRecord& league() const { return e4rm_; }  // data.pak E4RM
  int frontier_trainers() const;
  bool frontier_trainer(int index, FrontierTrainer* out) const;

 private:
  const uint8_t* find_item(uint32_t hash) const;

  const char* bttr_text(uint32_t offset) const;
  GalleryData gallery_;
  CardData cards_;
  WearData wear_;
  TownMap town_map_;

  PackRecord cevt_, ssws_, itmn_, itmd_, qust_, qstl_, bttr_, e4rm_, mnam_, anim_, flwr_;
  int ce_count_ = 0, ss_count_ = 0, item_count_ = 0;
  uint8_t sw_bits_[512] = {};
  Native natives_[kMaxNatives] = {};
  int native_count_ = 0;
};

}  // namespace pif::world
