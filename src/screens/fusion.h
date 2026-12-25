#pragma once
#include <cstdint>

#include "mon/mon_data.h"
#include "mon/pokemon.h"
#include "platform/coroutine.h"
#include "screens/sprite_picker.h"
#include "ui/screen.h"
#include "world/game_state.h"

// DNA Splicers from the Bag (pbDNASplicing, pbFuse and pbUnfuse in
// 052_AddOns/New Items effects.rb, PokemonFusionScene in
// 048_Fusion/PokemonFusion.rb). On an unfused Pokémon: pick the partner,
// pick which of the two fusions to make (the top screen shows both, as
// FusionPreviewScreen does), confirm, the fusion scene, then ability,
// nature and moveset. On a fused one: unfuse.
//
// Like the evolution scene the flow is straight-line code in a coroutine
// (D-045) and the screen draws whatever it waits for. Deviations are in
// D-055. The PC uses the same screen for Pokémon in its boxes (pbFuseFromPC,
// pbUnfuseFromPC). DNA and Super Splicers are used up, the Infinite ones stay.
namespace pif::screens {

class FusionScreen : public ui::Screen {
 public:
  enum : ui::Id { kContinueId = 200, kYesId, kNoId, kCancelId, kSpriteId, kChoice0 = 210, kPick0 = 220, kForget0 = 230 };
  enum class Req : uint8_t { None, Message, Confirm, Choice, Pick, Preview, Forget, Fusing, Done };
  static constexpr int kFuseFrames = 200;
  static constexpr int kMaxChoices = 3;

  // item: the splicers' symbol hash. Asks for the Pokémon, all in the party.
  bool open(const mon::MonData* data, world::GameState* gs, uint32_t item, ui::SpriteSource* sprites);
  // The PC: fuses a and b into result() and leaves storing it to the caller.
  bool open_pair(const mon::MonData* data, world::GameState* gs, uint32_t item, ui::SpriteSource* sprites,
                 const mon::Pokemon& a, const mon::Pokemon& b);
  // The PC: *p, in its place there, becomes its body; the head goes to a box.
  bool open_unfuse(const mon::MonData* data, world::GameState* gs, uint32_t item, ui::SpriteSource* sprites,
                   mon::Pokemon* p);
  bool finished() const { return finished_; }  // it was fused or unfused, not called off
  const mon::Pokemon& result() const { return result_; }

  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;
  ui::Screen* next() override { return &picker_; }

  Req request() const { return req_; }
  const char* text() const { return text_; }
  int choice_count() const { return n_choices_; }
  const char* choice(int i) const { return i >= 0 && i < n_choices_ ? choices_[i] : ""; }

  static bool is_splicers(uint32_t item);
  // selectSplicer: the splicers in the Bag, Infinite, Super, DNA; up to 3.
  static int owned_splicers(const world::GameState& gs, uint32_t out[3]);

 private:
  bool start(const mon::MonData* data, world::GameState* gs, uint32_t item, ui::SpriteSource* sprites);
  static void run(void* self);
  void flow();
  void fuse_flow(int first);
  int fuse_pair(const mon::Pokemon& a, const mon::Pokemon& b);  // 0: a is the body, 1: b is, -1: called off
  void unfuse_flow(mon::Pokemon& m, bool in_pc);
  void item_to_bag(mon::Pokemon* p);
  void use_item();
  int ask(Req r);
  void say(const char* fmt, const char* a = nullptr, const char* b = nullptr);
  bool confirm(const char* fmt, const char* a = nullptr, const char* b = nullptr);
  int choose(const char* prompt, const char* a, const char* b, const char* c = nullptr);
  int pick(const char* prompt);
  void learn_move(mon::Pokemon* p, uint16_t move);
  const char* name_of(const mon::Pokemon& m, char* buf, int cap) const;

  const mon::MonData* data_ = nullptr;
  world::GameState* gs_ = nullptr;
  ui::SpriteSource* sprites_ = nullptr;
  uint32_t item_ = 0;
  bool super_ = false, finished_ = false;
  mon::Pokemon pair_[2], result_;    // result_: the fusion just made
  bool has_pair_ = false;
  mon::Pokemon* boxed_ = nullptr;    // open_unfuse's
  platform::Coroutine co_;
  Req req_ = Req::None;
  int reply_ = 0;
  bool replied_ = false;
  uint32_t serial_ = 0, seen_serial_ = 0;
  int frame_ = 0;
  // What the top screen shows: one battler, or the two fusions to choose.
  uint16_t show_body_[2] = {}, show_head_[2] = {};
  uint8_t show_shiny_[2] = {};
  int shown_ = 0;
  uint8_t pick_ = 0;       // which drawing of the shown Pokémon, while only one is
  bool can_pick_ = false;  // Confirm offers the picker
  bool picking_ = false;
  SpritePicker picker_;
  const mon::Pokemon* forget_mon_ = nullptr;
  char text_[160] = {};
  char choices_[kMaxChoices][48] = {};
  int n_choices_ = 0;
  static constexpr int kLines = 3, kLineChars = 96;
  char lines_[kLines][kLineChars] = {};
  int line_n_ = 0;
  char wrapped_[160] = {};
};

}  // namespace pif::screens
