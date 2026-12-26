#pragma once
#include "ui/theme.h"
#include <cstdint>

#include "screens/common.h"
#include "ui/screen.h"
#include "world/game_state.h"

// The START menu (D-057): Pokédex, Pokémon, Bag, Map, Quests, Save, Options and Quit on the bottom
// screen, the player's card on the top. START or B closes it. Quit asks
// "Save before quitting?" and says how long ago the game was last saved.
namespace pif::screens {

struct StartMenuInfo {
  const char* player_name = "";
  const char* map_name = "";
  int money = 0;
  int badges = 0;
  uint32_t play_seconds = 0;
  int32_t since_save = -1;  // seconds since the last save or load; -1 = never saved
  int party = 0;
  bool town_map = false;  // the item is in the Bag
  bool quests = false;    // the Notebook or the Devon Scope is
  bool pokedex = false;  // Oak has given it
  const world::GameState* state = nullptr;  // for the Trainer Card
};

class StartMenuScreen : public ui::Screen {
 public:
  enum : ui::Id { kPartyId = 1, kBagId, kSaveId, kOptionsId, kQuitId, kCloseId, kSaveQuitId, kQuitNowId, kBackId, kCardId, kDexId, kMapId, kQuestsId };
  enum class Action : uint8_t { None, Party, Bag, Save, Options, SaveAndQuit, Quit, Card, Dex, Map, Quests };

  void open(const StartMenuInfo& info);
  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;

  Action action() const { return action_; }
  bool confirming_quit() const { return confirm_; }
  static constexpr int kAcross = 3, kTiles = 9;
  static ui::Rect tile_rect(int i) {
    // Fusion Lab puts the trainer card above the tiles (mock a3).
    const bool pixel = ui::theme().pixel;
    switch (ui::theme().look) {
      case ui::Look::JohtoTouch:  // round buttons, their names below: five and four
        return i < 5 ? rect_of(1 + i * 64, 61, 62, 75) : rect_of(33 + (i - 5) * 64, 141, 62, 75);
      case ui::Look::KantoClassic:  // a window with two columns; the player's name is on top of the second
        return i < 5 ? rect_of(13, 12 + i * 33, 146, 32) : rect_of(161, 45 + (i - 5) * 33, 146, 32);
      case ui::Look::UnovaSleek: return rect_of(8 + (i % kAcross) * 103, 54 + (i / kAcross) * 60, 98, 52);
      default: break;
    }
    const int x = 8 + (i % kAcross) * 103, y = (pixel ? 76 : 30) + (i / kAcross) * (pixel ? 54 : 58);
    return rect_of(x, y, 98, pixel ? 46 : 52);
  }
  // "3 min 12 s ago", "45 s ago" or "Not saved yet".
  static void since_text(int32_t seconds, char* out, int cap);

  static ui::Rect card_rect() {
    switch (ui::theme().look) {
      case ui::Look::JohtoTouch: return rect_of(8, 10, 305, 45);
      case ui::Look::KantoClassic: return rect_of(161, 12, 146, 32);
      case ui::Look::UnovaSleek: return rect_of(0, 0, 320, 45);
      default: return rect_of(8, 8, 304, 56);
    }
  }

 private:
  struct Tile {
    ui::Id id;
    const char* label;
    Action act;
    bool disabled;
    uint32_t colour;
    ui::px::Icon icon;
    const char* help[2];  // Kanto Classic's help window
  };
  void draw_card(ui::Painter& p, bool selected) const;
  void draw_tile(ui::Painter& p, const Tile& t, ui::Rect r, bool selected) const;
  static void draw_help(ui::Painter& p, const char* const (&help)[2]);
  StartMenuInfo info_;
  Action action_ = Action::None;
  bool confirm_ = false;
};

}  // namespace pif::screens
