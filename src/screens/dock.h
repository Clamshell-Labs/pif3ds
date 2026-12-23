#pragma once
#include <cstdint>

#include "mon/mon_data.h"
#include "mon/pokemon.h"
#include "screens/common.h"
#include "ui/screen.h"

// The overworld's bottom screen while walking (docs/TOUCH_UI.md 5.1):
// header (map, badges, clock), the party strip (tap = summary), the
// minimap area (drawn by the app) and the dock: Pokémon, Bag, Save. X
// gives the dock button focus (the player stops), B hands control back.
// While an event runs the dock is dimmed and does nothing.
namespace pif::screens {

struct DockInfo {
  const char* map_name = "";
  int badges = 0;
  int hour = 0, minute = 0;
  const mon::Party* party = nullptr;
  bool enabled = true;   // no event running, menu not disabled
  bool focused = false;  // the buttons own the D-pad (after X)
};

class DockPanel {
 public:
  enum : ui::Id { kMember0 = 1, kPartyId = 10, kBagId, kSaveId };
  enum class Kind : uint8_t { None, Party, Bag, Save, Summary, Leave };
  struct Action {
    Kind kind = Kind::None;
    int index = 0;  // Summary: the party member
  };

  Action update(ui::Ui& ui, const DockInfo& info, const mon::MonData* data, ui::SpriteSource* sprites);
  static ui::Rect minimap_rect() { return rect_of(6, 80, 308, 88); }
  static ui::Rect member_rect(int i) { return rect_of(8 + i * 51, 28, 48, 48); }
  static ui::Rect dock_rect(int i) { return rect_of(8 + i * 104, 176, 96, 58); }
};

}  // namespace pif::screens
