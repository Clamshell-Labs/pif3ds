#pragma once
#include "mon/pokemon.h"
#include "screens/common.h"
#include "ui/screen.h"
#include "world/game_state.h"

// The Hall of Fame after the Champion (HallOfFame_Scene#pbStartSceneEntry):
// the team enters one by one with its cry and data, then the welcome with the
// date and game mode, then the trainer's record. Entries aren't kept for the
// PC (D-079).
namespace pif::screens {

class HallOfFameScreen : public ui::Screen {
 public:
  enum : ui::Id { kNextId = 1 };
  enum class Step : uint8_t { Team, Welcome, Record };
  static constexpr int kSlide = 24, kStay = 150;  // frames per Pokémon: walking in, then its data

  // cry: called with the species id of each Pokémon as it arrives.
  void open(const mon::MonData* data, const world::GameState* gs, ui::SpriteSource* sprites,
            void (*cry)(uint32_t species, void* user), void* user);
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;
  Step step() const { return step_; }
  int shown() const { return shown_; }

 private:
  bool done_with_team() const { return shown_ + 1 >= team_.count; }
  const mon::MonData* data_ = nullptr;
  const world::GameState* gs_ = nullptr;
  ui::SpriteSource* sprites_ = nullptr;
  mon::Party team_;  // without the eggs
  void (*cry_)(uint32_t, void*) = nullptr;
  void* user_ = nullptr;
  Step step_ = Step::Team;
  int shown_ = 0, frame_ = 0;
  char date_[16] = {};
};

}  // namespace pif::screens
