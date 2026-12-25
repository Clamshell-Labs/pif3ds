#pragma once
#include "mon/mon_data.h"
#include "mon/pokemon.h"
#include "ui/screen.h"

// A trade (PokemonTrade_Scene): the player's Pokémon goes into its ball and
// off the top of the screen, the other trainer's ball drops in and opens. Three
// of our frames to one of the game's. Nothing is scaled: the Pokémon shrink
// and grow as a circle of their picture, like for a thrown ball.
namespace pif::screens {

class TradeScreen : public ui::Screen {
 public:
  enum : ui::Id { kContinueId = 1 };
  enum class Step : uint8_t { Intro, Send, Sends, Farewell, Receive, Got, Care };
  enum class Sound : uint8_t { Start, Recall, Absorb, Drop, Cry, End };

  // sent: the player's, given away; got: what came for it. Both must outlive the screen.
  void open(const mon::MonData* data, const mon::Pokemon* sent, const mon::Pokemon* got, const char* player,
            uint32_t player_id, const char* trader, ui::SpriteSource* sprites, void (*sound)(Sound, void* user), void* user);
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;
  Step step() const { return step_; }
  const mon::Pokemon* sent() const { return sent_; }
  const mon::Pokemon* got() const { return got_; }

  // What an animation shows at a frame.
  struct Pose {
    float ball_y = 0;
    bool ball = false, open = false;
    int window = 0;      // how much of the Pokémon's picture shows: 96 all, 0 nothing
    float mon_y = 0;     // the picture's top
  };
  static Pose sending(int frame);
  static Pose receiving(int frame);
  static const int kSendFrames, kReceiveFrames;

 private:
  void say(Step step);

  const mon::MonData* data_ = nullptr;
  const mon::Pokemon *sent_ = nullptr, *got_ = nullptr;
  const char *player_ = "", *trader_ = "";
  uint32_t player_id_ = 0;
  ui::SpriteSource* sprites_ = nullptr;
  void (*sound_)(Sound, void*) = nullptr;
  void* user_ = nullptr;
  Step step_ = Step::Intro;
  int frame_ = 0;
  char text_[2][96] = {};
};

}  // namespace pif::screens
