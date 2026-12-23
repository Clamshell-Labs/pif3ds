#pragma once
#include "mon/mon_data.h"
#include "mon/pokemon.h"
#include "ui/screen.h"

// An egg hatching (PokemonEggHatch_Scene): "Huh?", the egg shakes and cracks
// four times, a flash, and the Pokémon with its cry. The nickname question
// comes from the world afterwards, as for a gift.
namespace pif::screens {

class HatchScreen : public ui::Screen {
 public:
  enum : ui::Id { kContinueId = 1 };
  enum class Step : uint8_t { Huh, Egg, Hatched, Dex };
  enum class Sound : uint8_t { Start, Shake, Break, Cry, Fanfare };
  static constexpr int kWait = 90, kShake = 24, kFlash = 24, kHold = 45;

  // p: just hatched (mon::hatch). new_species: not in the Pokédex yet.
  void open(const mon::MonData* data, const mon::Pokemon* p, bool new_species, ui::SpriteSource* sprites,
            void (*sound)(Sound, void* user), void* user);
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;
  Step step() const { return step_; }
  const mon::Pokemon* pokemon() const { return p_; }

 private:
  // Frame at which shake i starts; i == 4: the shell breaks.
  static int shake_at(int i);
  const mon::MonData* data_ = nullptr;
  const mon::Pokemon* p_ = nullptr;
  ui::SpriteSource* sprites_ = nullptr;
  void (*sound_)(Sound, void*) = nullptr;
  void* user_ = nullptr;
  Step step_ = Step::Huh;
  bool new_species_ = false;
  int frame_ = 0;
  char text_[96] = {};
};

}  // namespace pif::screens
