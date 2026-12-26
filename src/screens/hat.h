#pragma once
#include <cstdint>

#include "mon/mon_data.h"
#include "screens/choice.h"
#include "screens/common.h"
#include "ui/screen.h"
#include "world/game_state.h"
#include "world/script.h"
#include "world/wear.h"

// A Pokémon's hat (PokemonHatScreenPresenter.rb and pbPokemonHat): one of the
// player's own hats is chosen, turned over and moved around on its picture.
namespace pif::screens {

class HatScreen : public ui::Screen {
 public:
  enum : ui::Id { kBackId = 1, kDoneId, kPrevId, kNextId, kFlipXId, kFlipYId, kResetId, kChoice0 = 20 };
  enum class Step : uint8_t { Menu, Remove, Pick, Place, Reset, Over };

  void connect(world::GameState* gs, const world::WearData* wear) { gs_ = gs, wear_ = wear; }
  // canPutHatOnPokemon, plus having a hat at all.
  bool allowed(const mon::Pokemon& m) const;
  void open(const mon::MonData* data, ui::SpriteSource* sprites, mon::Pokemon* m);
  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;

  Step step() const { return step_; }
  const mon::Hat& preview() const { return hat_; }
  static constexpr ui::Rect kPad{8, 34, 304, 126};

 private:
  void go(Step s, ui::Ui& ui);
  void show(int i);
  void move(int dx, int dy);
  void turn_over();
  int ask(ui::Ui& ui, const char* question, const char* const* options, int n);
  void update_pick(ui::Ui& ui);
  void update_place(ui::Ui& ui);

  world::GameState* gs_ = nullptr;
  const world::WearData* wear_ = nullptr;
  const mon::MonData* data_ = nullptr;
  ui::SpriteSource* sprites_ = nullptr;
  mon::Pokemon* mon_ = nullptr;
  mon::Species species_;
  mon::Hat hat_;
  uint16_t owned_[world::GameState::kOutfits] = {};
  int n_ = 0, at_ = 0;
  Step step_ = Step::Menu, from_ = Step::Pick;  // from_: where Reset goes back to
  int held_ = 0;                                // frames the D-pad has been held
  int drag_x_ = 0, drag_y_ = 0;
  bool dragging_ = false;
  MessageOverlay msg_;
};

}  // namespace pif::screens
