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
    const int x = 8 + (i % kAcross) * 103, y = (pixel ? 76 : 30) + (i / kAcross) * (pixel ? 54 : 58);
    return rect_of(x, y, 98, pixel ? 46 : 52);
  }
  // "3 min 12 s ago", "45 s ago" or "Not saved yet".
  static void since_text(int32_t seconds, char* out, int cap);

 private:
  StartMenuInfo info_;
  Action action_ = Action::None;
  bool confirm_ = false;
};

}  // namespace pif::screens
