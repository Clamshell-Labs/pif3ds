#pragma once
#include <cstdint>

#include "mon/evolution.h"
#include "mon/mon_data.h"
#include "mon/pokemon.h"
#include "platform/coroutine.h"
#include "ui/screen.h"

// Evolution after a battle (PokemonEvolutionScene and pbLearnMove, IF's
// 013_Items version): "What? X is evolving!", the two sprites flashing on the
// top screen (B stops it), the new species, the Pokédex, and the moves it
// learns on evolving, with the forget-a-move prompts. A fusion whose halves
// can both evolve asks which one first (prompt_evolution_choice).
//
// The flow is straight-line code run as a coroutine, like the battle
// (D-045); the screen shows whatever it waits for.
namespace pif::screens {

// The Pokédex as the evolution scene needs it.
class DexSink {
 public:
  virtual ~DexSink() = default;
  virtual bool owned(uint32_t species) = 0;
  virtual void set_owned(uint32_t species) = 0;
};

class EvolutionScreen : public ui::Screen {
 public:
  enum : ui::Id { kContinueId = 160, kYesId, kNoId, kChoice0, kForget0 = 170 };
  enum class Req : uint8_t { None, Message, Confirm, Choice, Forget, Evolving, Done };

  static constexpr int kEvolveFrames = 240;  // the flashing, before "Congratulations!"

  // check: from mon::check_evolution_on_level_up for *p.
  bool open(const mon::MonData* data, mon::Pokemon* p, const mon::EvolutionCheck& check, ui::SpriteSource* sprites,
            DexSink* dex, bool can_cancel = true);
  // A Rare Candy (pbChangeLevel): the new level, its moves, then a level-up
  // evolution if one is due.
  bool open_rare_candy(const mon::MonData* data, mon::Pokemon* p, int map_id, bool day, ui::SpriteSource* sprites,
                       DexSink* dex);

  // DNA Reversers (reverseFusion): the body becomes the head and back. *p must
  // be a fusion.
  bool open_reverse(const mon::MonData* data, mon::Pokemon* p, ui::SpriteSource* sprites, DexSink* dex);

  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;

  Req request() const { return req_; }
  const char* text() const { return text_; }
  bool evolved() const { return evolved_; }

 private:
  static void run(void* self);
  void flow();
  int ask(Req r);
  void say(const char* fmt, const char* a = nullptr, const char* b = nullptr);
  bool confirm(const char* fmt, const char* a = nullptr);
  void learn_move(uint16_t move);
  void rare_candy();

  const mon::MonData* data_ = nullptr;
  mon::Pokemon* p_ = nullptr;
  mon::EvolutionCheck check_;
  ui::SpriteSource* sprites_ = nullptr;
  DexSink* dex_ = nullptr;
  platform::Coroutine co_;
  Req req_ = Req::None;
  int reply_ = 0;
  bool replied_ = false;
  uint32_t serial_ = 0, seen_serial_ = 0;
  int frame_ = 0;
  bool evolved_ = false;
  bool can_cancel_ = true;
  bool reversing_ = false;
  bool day_ = true;
  int candy_map_ = -1;  // Rare Candy: the map it is used on, else -1
  uint16_t old_body_ = 0, old_head_ = 0;
  uint8_t old_pick_ = 0, old_shiny_ = 0, new_shiny_ = 0;
  mon::Hat old_hat_;
  uint16_t new_body_ = 0, new_head_ = 0;
  char text_[160] = {};
  const char* choices_[3] = {};
  static constexpr int kLines = 3, kLineChars = 96;
  char lines_[kLines][kLineChars] = {};
  int line_n_ = 0;
  char wrapped_[160] = {};
};

}  // namespace pif::screens
