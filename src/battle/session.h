#pragma once
#include <cstdint>

#include "battle/ai.h"
#include "battle/battle.h"
#include "platform/coroutine.h"

// A battle played by a person (D-045): the engine runs as a coroutine and
// every Scene call it makes becomes a Request that the battle screen answers
// over as many frames as it needs (messages, menus, HP bars, the ball
// shaking). Only one side runs at a time, so the screen reads the Battle and
// the View directly whenever a request is pending.
namespace pif::battle {

struct BattleSetup {
  const MonData* data = nullptr;
  Peer* peer = nullptr;
  Pokemon* party = nullptr;  // the player's party, changed in place
  int party_count = 0;
  const char* player_name = "";
  uint32_t player_id = 0;
  int32_t* money = nullptr;
  int badge_count = 0;
  int map_id = 0;
  int time_of_day = 0;
  uint32_t seed = 1;
  bool can_lose = false;
  bool can_run = true;
  bool no_balls = false;  // "It's too agitated to aim!"
  bool internal = true;   // false: no EXP, money or items (the Battle Tower)
  bool money_gain = true, exp_gain = true;  // the battle rules "noMoney" and "noExp"
  Weather weather = Weather::None;  // outside
  bool easy = false, hard = false, switch_style = true, level_caps = false, no_reviving = false, no_healing = false;
  bool foe_flees = false;  // a roaming Pokémon
  int safari_balls = 0;  // > 0: a Safari Zone battle with this many balls
  // Foe: a wild party (trainer == nullptr) or a trainer's.
  const Pokemon* foe = nullptr;
  int foe_count = 0;
  const Trainer* trainer = nullptr;
  // Larger battles (setBattleMode): how many fight on each side. A second
  // trainer against the player, and a partner beside them.
  int mine_size = 1, foe_size = 1;
  const Trainer* trainer2 = nullptr;
  const Pokemon* foe2 = nullptr;
  int foe2_count = 0;
  const Trainer* partner = nullptr;
  const Pokemon* partner_party = nullptr;
  int partner_count = 0;
};

class BattleSession : public Scene {
 public:
  enum class Req : uint8_t {
    None,
    Message,     // text(): wait for A / tap, or a moment
    Confirm,     // text(): Yes (reply 1) / No (reply 0)
    Command,     // reply 0 Fight, 1 Bag, 2 Pokémon, 3 Run; -1 back to the Pokémon before (not when `first`)
    Fight,       // reply move slot, -1 back, -3 Shift (when can_shift)
    Target,      // reply a battler out of `targets`, -1 back
    Party,       // reply party index, -1 cancel (only when can_cancel); prompt set = any member
    Choice,      // text() with options[option_count]: reply the choice or cancel_value
    Item,        // reply_item(ball, target), or reply(-1) for back
    Name,        // text(): type a nickname for `species`: reply_text
    DexEntry,    // show the Pokédex page of `pokemon`; reply(0) when it closes
    ForgetMove,  // reply slot 0-3, -1 = don't learn new_move
    Anim,        // an animation to play; reply(0) when it ends
    Done,        // the battle is over: decision()
  };
  enum class Anim : uint8_t { None, Intro, SendOut, Recall, Faint, Hp, Throw, Caught, Splash, Move, Common };

  struct Request {
    Req kind = Req::None;
    int idx = 0;               // battler (Command, Fight, Party, Item)
    bool can_cancel = false;   // Party
    bool first = true;         // Command: nobody has an order yet this round
    bool can_shift = false;    // Fight
    uint8_t targets = 0;       // Target: one bit for each battler
    Anim anim = Anim::None;
    int target = 0;            // Anim: the battler
    int from_hp = 0, to_hp = 0;  // Anim::Hp
    int hit = -1;              // Anim::Hp from an attack: 0 normal, 1 weak, 2 strong; -1 otherwise
    int shakes = 0;            // Anim::Throw
    uint32_t fx = 0;           // Anim::Move: the move; Anim::Common: the animation's name
    int fx_hit = 0;            // Anim::Move: which hit
    int fx_user = -1, fx_target = -1;  // battlers, -1 = nobody
    uint32_t ball = 0;         // Anim::Throw
    bool critical = false;     // Anim::Throw: a critical capture
    const Pokemon* pokemon = nullptr;  // ForgetMove, DexEntry
    int new_move = -1;                 // ForgetMove
    const char* species = nullptr;     // Name
    const char* prompt = nullptr;      // Party: pbChoosePokemon's help text
    const char* options[4] = {};       // Choice
    int option_count = 0;
    int cancel_value = -1;
    uint32_t serial = 0;               // changes with every request
  };

  // What the battle scene shows, kept up to date by the scene calls.
  struct View {
    bool visible[kMaxBattlers] = {};
    int shown_hp[kMaxBattlers] = {};  // the HP bar (animated by the screen)
    int splash = -1;                  // battler whose ability banner is up
    char message[kMsgBytes] = {};     // the last message (stays until the next)
  };

  static constexpr size_t kStackBytes = 128 * 1024;

  // Copies the foe party and starts the coroutine; nothing runs until the
  // first step(). False if a battle is already running.
  bool begin(const BattleSetup& setup);
  // Runs the engine until its next request (does nothing while one is
  // pending). Returns the pending request.
  const Request& step();
  const Request& request() const { return req_; }
  void reply(int value);
  void reply_item(uint32_t item, int target);
  void reply_text(const char* text);

  Battle& battle() { return battle_; }
  const View& view() const { return view_; }
  View& view() { return view_; }
  const char* text() const { return view_.message; }
  bool done() const { return req_.kind == Req::Done; }
  int decision() const { return battle_.decision; }
  const Pokemon& foe(int i) const { return foes_[i]; }  // after the battle: what is left of it
  // Party levels at the start (pbEvolutionCheck's currentLevels).
  int start_level(int i) const { return i >= 0 && i < kMaxParty ? start_levels_[i] : 0; }

  // Sounds the battle asked for, oldest first; the overworld plays them.
  enum class Sound : uint8_t { None, WildVictory, TrainerVictory, Capture, Cry, Effect };
  struct SoundEvent {
    Sound kind = Sound::None;
    uint32_t species = 0;  // Cry: the base species whose cry plays (a fusion's head)
    int pitch = 100;       // Cry: 75 + 25 * hp / total hp, as play_cry_from_pokemon
    uint32_t effect = 0;   // Effect: the sound's key
    int volume = 100;      // Effect
  };
  bool take_sound(SoundEvent* out);

  // From the screen, as an animation plays.
  void play_effect(uint32_t key, int volume, int pitch);
  void play_cry(int battler);

  bool animations = false;  // the screen can play Anim::Move and Anim::Common, and is to
  bool dex_pages = false;  // the screen can show a Pokédex page (Req::DexEntry)

  // Scene
  void wild_battle_success() override { push_sound(Sound::WildVictory, 0); }
  void trainer_battle_success() override { push_sound(Sound::TrainerVictory, 0); }
  void display(const char* msg) override;
  bool display_confirm(const char* msg) override;
  void hp_changed(const Battler& b, int old_hp, bool anim) override;
  void hit(const Battler& b, int old_hp, int effectiveness) override;
  void move_animation(uint32_t move, int hit, const Battler& user, const Battler* target) override;
  void common_animation(uint32_t name, const Battler* user, const Battler* target) override;
  void start_battle(Battle&) override;
  void send_out(const Battler& b, bool start_battle) override;
  void recall(int idx) override;
  void faint(const Battler& b) override;
  void ability_splash(const Battler& b) override;
  void hide_ability_splash(const Battler& b) override;
  void end_battle(int decision) override;
  void refresh() override;
  int forget_move(const Pokemon& p, int new_move) override;
  bool item_menu(Battle&, int idx, uint32_t* item, int* target) override;
  void throw_ball(uint32_t ball, int shakes, bool critical, int target) override;
  void throw_success() override;
  int command_menu(Battle& battle, int idx, bool first) override;
  int fight_menu(Battle& battle, int idx) override;
  int choose_target(Battle& battle, int idx, Target target) override;
  void swap_battlers(int a, int b) override;
  int party_screen(Battle& battle, int idx, bool can_cancel) override;
  int choose(const char* msg, const char* const* options, int n, int cancel_value) override;
  int choose_party_member(Battle& battle, const char* prompt) override;
  void dex_entry(const Pokemon& p) override;
  bool nickname(const Pokemon& p, const char* species, char* out, size_t size) override;

 private:
  static void run(void* self);
  int ask(const Request& r);  // coroutine side: post r, wait for the reply
  void animate(Anim a, int target);
  void change_hp(const Battler& b, int old_hp, int hit);
  void effect(Anim a, uint32_t what, int hit, const Battler* user, const Battler* target);
  void push_sound(Sound kind, uint32_t species, int pitch = 100);
  void push_cry(const Battler& b);
  void sparkle(const Battler& b);  // a shiny one's stars as it comes out

  static constexpr int kMaxSounds = 16;
  SoundEvent sounds_[kMaxSounds];
  int sound_head_ = 0, sound_count_ = 0;

  Battle battle_;
  TrainerAi ai_;
  Trainer trainer_;
  Pokemon foes_[kMaxSideParty];  // the second trainer's after the first's
  Pokemon partners_[kMaxParty];
  int thrown_at_ = 1;  // the battler the last ball went for
  int start_levels_[kMaxParty] = {};
  platform::Coroutine co_;
  Request req_;
  View view_;
  int reply_ = 0;
  uint32_t reply_item_ = 0;
  int reply_target_ = 0;
  char reply_text_[mon::kNicknameBytes] = {};
  bool replied_ = false;
  uint32_t serial_ = 0;
};

}  // namespace pif::battle
