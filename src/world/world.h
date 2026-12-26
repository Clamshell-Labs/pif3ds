#pragma once
#include <cstddef>
#include <cstdint>

#include "core/arena.h"
#include "core/pack.h"
#include "world/charset.h"
#include "world/day_tone.h"
#include "world/encounters.h"
#include "world/events.h"
#include "world/game_state.h"
#include "world/interpreter.h"
#include "world/map.h"
#include "world/map_anims.h"
#include "world/randomizer.h"
#include "world/screen_fx.h"
#include "world/script.h"
#include "world/terrain.h"

namespace pif::world {

// Positions use sub-tile units: kSub per tile. 240 makes the game's speeds
// whole numbers at 60 fps (walking = 16 per frame, 15 frames per tile).
constexpr int kSub = 240;
constexpr int kTilePx = 16;
constexpr int kSubPerPx = kSub / kTilePx;  // 15

// Essentials move speeds 1..6 in sub-units per frame at 60 fps
// (Game_Character#move_speed=: 3.2/6.4/12.8/25.6/32/64 quarter-pixels at 40 fps).
int move_speed_sub(int speed);
constexpr int kWalkSpeed = 16;  // speed 3
constexpr int kRunSpeed = 32;   // speed 4
constexpr int kBikeSpeed = 40;  // speed 5

struct Blob {
  const uint8_t* data = nullptr;
  size_t size = 0;
  explicit operator bool() const { return data != nullptr; }
};

// Where map packs come from (SD card on the console, memory in host tests).
// One background read at a time; neighbours of the current map are streamed
// in with begin_read/poll so crossing a map edge never waits on the SD card.
class PackSource {
 public:
  enum class Poll { Idle, Pending, Done, Failed };

  virtual ~PackSource() = default;
  // Blocking read of map_NNN.pak into the arena; empty Blob if it does not exist.
  virtual Blob read_map(int map_id, Arena& arena) = 0;
  // Arena bytes the map needs, with the tables made from it. 0 = not known.
  virtual size_t map_bytes(int map_id) {
    (void)map_id;
    return 0;
  }
  // Starts a background read. The arena must not be touched until poll()
  // reports Done or Failed. The default implementation reads immediately.
  virtual void begin_read(int map_id, Arena& arena) {
    async_ = read_map(map_id, arena);
    async_state_ = async_ ? Poll::Done : Poll::Failed;
  }
  // Done: *out holds the pack; *crc_checked tells whether the CRC was
  // verified already. Done/Failed are reported once, then the source is Idle.
  virtual Poll poll(Blob* out, bool* crc_checked) {
    const Poll p = async_state_;
    if (p == Poll::Done) *out = async_;
    *crc_checked = false;
    if (p == Poll::Done || p == Poll::Failed) async_state_ = Poll::Idle;
    return p;
  }
  // Blocks until the read in flight (if any) has finished.
  virtual void wait() {}

 private:
  Blob async_;
  Poll async_state_ = Poll::Idle;
};

struct PlayerInput {
  int dir = 0;          // 2/4/6/8 or 0 (Input.dir4)
  bool run = false;     // B held (Input::ACTION in Essentials)
  bool action = false;  // A pressed this frame (Input::USE)
  bool action_held = false;
  bool back = false;    // B pressed this frame (Input::BACK)
};

// A move route being followed (Game_Character @move_route*). Forced routes
// (Set Move Route) are copied into the world's route pool; autonomous page
// routes point into the map's pack.
struct RouteState {
  const uint8_t* data = nullptr;  // flags byte, then commands
  uint16_t size = 0, pc = 1;
  bool forcing = false;
  int8_t pool = -1;               // forced route buffer in use
  const uint8_t* saved = nullptr; // autonomous route resumed after a forced one
  uint16_t saved_size = 0, saved_pc = 1;
  int wait = 0;
};

struct Player {
  int x = 0, y = 0;            // tile, in the current map's coordinates
  int32_t real_x = 0, real_y = 0;  // sub-units
  int dir = kDown;
  int pattern = 0;
  int anime_acc = 0;           // pattern timer, in sub-units travelled x2
  int speed = kWalkSpeed;
  int carry = 0;               // distance left over when a step ended mid-frame
  bool moved_last = false, moved_this = false;
  bool was_moving = false;
  bool running = false;        // drawing the run sheet
  bool jumping = false;
  int32_t jump_distance = 0, jump_left = 0;
  int jump_peak_px = 0;
  int lastdir = 0;
  uint32_t lastdir_frame = 0;
  int bush_depth_px = 0;
  bool through = false, transparent = false;
  uint8_t opacity = 255;
  int route_speed = kWalkSpeed;  // speed while a move route drives the player
  RouteState route;

  bool moving() const { return real_x != x * kSub || real_y != y * kSub; }
  // Pixel position (top-left of the tile the sprite stands on), current map.
  // Rounded like Game_Character#screen_x; real_* is never negative.
  int px() const { return (real_x + kSubPerPx / 2) / kSubPerPx; }
  int py() const { return (real_y + kSubPerPx / 2) / kSubPerPx; }
  // Extra (negative) y offset while jumping, in pixels (Game_Character#screen_y).
  int jump_offset_px() const;
};

// A map event as a character (Game_Event / Game_Character), in its own
// map's coordinates.
struct EventState {
  int16_t page = -1;  // global page index in the slot's EventTable, -1 = none
  int16_t x = 0, y = 0;
  int32_t real_x = 0, real_y = 0;  // sub-units
  uint8_t dir = kDown;
  uint8_t pattern = 0, original_pattern = 0;
  int anime_acc = 0;
  // Settings from the page, changed by move routes.
  uint16_t sheet = kNoSheet;
  // Game_Character#character_name != "": solid unless Through (kPageNamedGraphic).
  bool has_graphic() const { return sheet != kNoSheet || (flags & kPageNamedGraphic) != 0; }
  uint8_t flags = 0;  // kPage* bits
  uint8_t move_type = 0, move_speed = 3, move_freq = 3, opacity = 255;
  int stop_count = 0;
  bool moved_last = false, moved_this = false;
  bool locked = false, erased = false;
  uint8_t temp_switches = 0;  // setTempSwitchOn, bit per A..D
  int8_t parallel = -1;       // parallel-process interpreter in use
  bool jumping = false;
  int32_t jump_distance = 0, jump_left = 0;
  int jump_peak_px = 0, jump_count = 0;
  RouteState route;
  uint8_t walk_dir = 0;      // the last step a forced route took, 0 = none
  uint32_t walk_frame = 0;   // when it was taken

  bool moving() const { return real_x != x * kSub || real_y != y * kSub; }
  int px() const { return (real_x + kSubPerPx / 2) / kSubPerPx; }  // may be negative
  int py() const { return (real_y + kSubPerPx / 2) / kSubPerPx; }
  int jump_offset_px() const;
};

// Someone walking out of a scene (D-073). The game's routes end just outside
// the PC's 16 x 12 tile view, where the event is then removed; the 3DS shows
// 25 x 15 tiles, so there it would stop and vanish in plain sight. The walk is
// carried on from there, for show only: the event itself stays where the
// script put it. Coordinates are the event's map's.
struct ExitWalk {
  bool active = false;
  bool gone = false;     // the script has removed the event
  bool outside = false;  // off the screen: nothing left to draw
  uint8_t slot = 0, dir = kDown, opacity = 255, pattern = 0;
  uint32_t generation = 0;
  int16_t ev = 0;
  uint16_t sheet = kNoSheet;
  int16_t x = 0, y = 0;            // the tile being walked to
  int32_t real_x = 0, real_y = 0;  // sub-units
  int speed = kWalkSpeed, anime_acc = 0;

  bool moving() const { return real_x != x * kSub || real_y != y * kSub; }
  int px() const { return (real_x + kSubPerPx / 2) / kSubPerPx; }
  int py() const { return (real_y + kSubPerPx / 2) / kSubPerPx; }
};

// Someone walking behind the player (DependentEvents), in the current map's
// coordinates like the player. Who it is: GameState::followers.
struct FollowerWalk {
  int x = 0, y = 0;
  int32_t real_x = 0, real_y = 0;  // sub-units
  uint8_t dir = kDown, pattern = 0;
  int speed = kWalkSpeed, anime_acc = 0;
  bool jumping = false;
  int32_t jump_distance = 0, jump_left = 0;
  int jump_peak_px = 0;

  bool moving() const { return real_x != x * kSub || real_y != y * kSub; }
  int px() const { return (real_x + kSubPerPx / 2) / kSubPerPx; }
  int py() const { return (real_y + kSubPerPx / 2) / kSubPerPx; }
  int jump_offset_px() const;
};

// The message box contents the app should show (pbMessage).
// A battle an event script or a grass step asked for; the app runs it and
// reports back with World::finish_battle (pbWildBattle, pbTrainerBattle).
//
// What setBattleRule asked of the next battle ($PokemonTemp.battleRules).
struct BattleRules {
  uint8_t mine = 0, foes = 0;  // how many fight on each side; 0 = not said
  bool trio = false;           // "birdboss": Giovanni's three birds against one
  bool no_partner = false, no_money = false, no_exp = false;
  bool can_lose = false, cannot_run = false;
  uint32_t moves[2][4] = {};  // of two wild Pokémon (setPokemonMoves)
  uint32_t ability = 0;       // of both
  // "double", "1v3" and so on. False if it is no size.
  bool set_size(const char* name);
};

struct BattleRequest {
  enum class Kind : uint8_t { None, Wild, Trainer };
  Kind kind = Kind::None;
  uint32_t species = 0;  // wild: id_number or fusion id
  int level = 0;
  int roamer = -1;  // wild: a roaming Pokémon
  bool shiny = false;
  uint32_t trainer_type = 0;  // trainer: type symbol hash
  char trainer_name[32] = {};
  int version = 0;
  char end_speech[192] = {};  // empty: the trainer's own lose text
  bool can_lose = false, can_run = true;
  int force_level = 0;  // trainer: every Pokémon at this level (OVERRIDE_BATTLE_LEVEL_SWITCH)
  // customTrainerBattle: this party instead of the trainer's own.
  uint32_t custom[mon::kPartySize] = {};
  int custom_count = 0;
  int outcome_var = 1;
  uint32_t more[2] = {};  // wild: the ones beside it (pbDoubleWildBattle, pb1v3WildBattle)
  int more_level[2] = {};
  bool no_balls = false;  // "It's too agitated to aim!"
  bool team = false;      // trainer: World::foe_team() (League rematches)
  int full_restores = 0;  // with team: how many the trainer carries
  bool frontier = false;  // against GameState::frontier.foe: no EXP, money or items
  bool safari = false;  // the app sets it for a Safari Zone battle
  bool from_event = false;  // an event waits for the result
  // A second trainer beside the first (pbDoubleTrainerBattle, or two who
  // spotted the player at once).
  uint32_t second_type = 0;
  char second_name[32] = {};
  int second_version = 0;
  char second_speech[192] = {};
  int waited = 0;  // the event of the first of two such trainers: beaten too
  BattleRules rules;
  bool with_partner = false;  // the partner fights along (settle)

  // The sizes and the partner's part, once the foes are counted
  // (pbWildBattleCore, pbTrainerBattleCore).
  void settle(bool has_partner, int foe_count);
};

// Text an event asks the player to type (pbEnterNPCName); the app shows the
// keyboard and answers with World::finish_text.
struct TextRequest {
  char prompt[96] = {};
  char initial[32] = {};
  char fallback[mon::kNicknameBytes + 16] = {};  // what an empty entry turns into; "" = initial
  int min_len = 0, max_len = 10;
};

// A Poké Mart an event opens (pbPokemonMart); the app shows the shop and
// answers with World::finish_mart.
struct MartRequest {
  static constexpr int kMaxStock = 48;
  uint32_t stock[kMaxStock] = {};  // item symbol hashes, in the clerk's order
  int count = 0;
  bool cant_sell = false;
  bool points = false;  // paid for in points, not money
  char speech[96] = {};  // the greeting; empty = "Welcome! How may I serve you?"
};

// A screen an event opens and waits for: a Game Corner game (pbSlotMachine,
// pbVoltorbFlip; coins are GameState::coins), the Hall of Fame, the credits or
// the save card. The app answers with World::finish_game.
struct GameRequest {
  enum class Kind : uint8_t {
    Slots, VoltorbFlip, HallOfFame, Credits, Save,
    Rest,   // save without asking, where the Battle Tower's challenge started
    Title,  // back to the title screen (event command 354)
    Hatch,  // the egg in party slot `slot` hatched
    Cards,  // the Trainer Card printer: `cards`, each at `price`
    TownMap,  // a map on a wall (pbShowMap)
    Randomizer,  // the randomizer's settings (openRandomizerMenu)
    Trade,  // party slot `slot` came for `sent`, from `trader`
    Wear,   // clothes, hats or hair (`wear`); a shop sells `cards`
  };
  enum class WearMode : uint8_t { Shop, Wardrobe, Dye };
  Kind kind = Kind::Slots;
  int difficulty = 1;  // slots: 0 easy, 1 normal, 2 hard
  int slot = 0;
  static constexpr int kMaxCards = 400;
  uint32_t cards[kMaxCards] = {};
  int card_count = 0, price = 0;
  WearMode wear_mode = WearMode::Shop;
  WearKind wear = WearKind::Hat;
  bool free = false;
  bool new_species = false;  // Hatch: not in the Pokédex yet
  mon::Pokemon sent;
  char trader[48] = {};
};

struct MessageState {
  enum class Purse : uint8_t { None, Money, Coins };
  static constexpr int kTextLen = 512, kMaxChoices = 12, kChoiceLen = 64;
  bool active = false;
  uint32_t serial = 0;      // changes whenever the text or the choices change
  bool keep_open = false;   // choices follow this text
  char text[kTextLen] = ""; // escapes expanded: '\n' breaks, '\x01' + '0'..'9' colours
  Purse purse = Purse::None;  // \\G, \\CN: show the player's money or coins
  int choice_count = 0;     // > 0: show choices once the text is out
  int cancel_value = -1;    // value B returns, -1 = B does nothing
  char choices[kMaxChoices][kChoiceLen] = {};
};

// The elemental plates and their types (Kernel.getPlateType).
constexpr int kPlateCount = 17;
extern const char* const kPlates[kPlateCount][2];

// listLegendaryPokemonIds (BattleLounge.rb).
bool is_legendary(int dex);

// What the game asks its sprite folder: whether someone drew a fusion, and who.
class SpriteFacts {
 public:
  virtual ~SpriteFacts() = default;
  virtual bool drawn(uint16_t body, uint16_t head) const = 0;
  virtual const char* artist(uint16_t body, uint16_t head) const = 0;  // or nullptr
  // `want` sprites {body, head} by this artist, or by any who has that many
  // (name nullptr). Returns the artist, or nullptr.
  virtual const char* exhibit(const char* name, uint32_t seed, int want, uint16_t (*out)[2]) const {
    (void)name, (void)seed, (void)want, (void)out;
    return nullptr;
  }
};

// "Guess That Fusion" at Goldenrod's Radio Tower (FusionQuiz). The app shows
// the fusion and the score while `on`.
struct Quiz {
  enum class Step : uint8_t { Round, Ask, Answer, Confirm, Next, RoundOver, MoveOn, Quit, Done };
  static constexpr int kQueue = 8;
  bool on = false;
  bool shown = false, hidden = true;  // a picture is up; only its outline
  uint16_t body = 0, head = 0;
  int score = 0, streak = 0;
  // Internals.
  Interpreter* owner = nullptr;
  Step step = Step::Round;
  bool advanced = false, gave_up = false, correct = false;
  int rounds = 3, round = 0, question = 0;  // question: 0 body, 1 head, 2 and 3 the second chances
  bool right[2] = {};
  uint16_t options[2][4] = {};
  int order[4] = {};
  char typed[32] = {};
  char queue[kQueue][200] = {};
  bool reveal[kQueue] = {};
  int queued = 0, said = 0;
};

struct MapSlot {
  bool used = false;
  int map_id = 0;
  int ox = 0, oy = 0;  // origin in the current map's tile coordinates
  uint32_t generation = 0;
  Arena arena;          // pack bytes + per-slot tables; renderers allocate here too
  PackView pack;
  MapData map;
  CharAtlas chars;
  EventTable events;
  EventState* ev = nullptr;
  Backdrop backdrop;
};

// Overworld simulation: the current map and its connected neighbours, the
// player, events and the event interpreter. No 3DS APIs; host-tested.
class World : public ScriptHost, public SwitchSource {
 public:
  static constexpr int kMaxSlots = 7;  // the most connected map (Kindle Road, 559) has 6 neighbours
  static constexpr int kFadeFrames = 12;
  static constexpr int kMaxParallel = 16;
  static constexpr int kRoutePool = 24;
  static constexpr int kRouteBytes = 512;
  static constexpr size_t kMainScriptBytes = 64 * 1024;
  static constexpr int kMaxExitWalks = 4;
  static constexpr int kViewW = 400, kViewH = 240;      // the top screen
  static constexpr int kPcViewW = 256, kPcViewH = 192;  // what the PC game shows of a map, at 16 px a tile

  // slot_mem holds mem_bytes, shared by all slots: each map takes what
  // PackSource::map_bytes says, or a kMaxSlots-th. All pointers must outlive the
  // World. scripts may be null (no common events, natives or script switches).
  bool init(void* slot_mem, size_t mem_bytes, PackSource* source, const TerrainTable* terrain, GameState* gs,
            const ScriptData* scripts = nullptr, const mon::MonData* mons = nullptr);

  // Puts the player on a map without a fade (new game / debug).
  bool start(int map_id, int x, int y, int dir);
  // Queues a transfer (Transfer Player); dir 0 keeps the facing.
  void transfer(int map_id, int x, int y, int dir, bool fade = true);
  void update(const PlayerInput& in);

  // Message box: the app shows message() while it is active and calls
  // close_message with the chosen index (or -1) when the player dismisses it.
  const MessageState& message() const { return msg_; }
  void close_message(int choice);
  bool event_running() const { return main_.running(); }
  // Darkness has spread to this outdoor map of Kanto.
  bool kanto_dark(int map) const;
  DayTone day_tone() const;  // on the map the player is on
  // Whether wild Pokémon here may have their hidden abilities today.
  bool hidden_ability_map() const;

  // Screen tone (Change Screen Color Tone), -255..255 per channel.
  void tone(int* r, int* g, int* b, int* gray) const;

  // Camera top-left in current-map pixels for a view of view_w x view_h.
  void camera(int view_w, int view_h, int* cam_x, int* cam_y) const;

  const Player& player() const { return player_; }
  int standing_on() const { return terrain_tag_at(player_.x, player_.y); }  // the terrain tag's number
  MapSlot& slot(int i) { return slots_[i]; }
  const MapSlot& slot(int i) const { return slots_[i]; }
  int current_slot() const { return current_; }
  // While the player walks into or out of a door (see world.cpp): the map
  // pixel row above which the player sprite is hidden.
  bool door_clip_y(int* out_px) const;
  const MapSlot* current() const { return current_ >= 0 ? &slots_[current_] : nullptr; }
  uint8_t fade_alpha() const;  // 0 = clear, 255 = black
  uint32_t frame() const { return frame_; }
  const char* status() const { return status_; }
  void set_status(const char* fmt, ...);  // a line for the debug overlay
  uint32_t status_age() const { return frame_ - status_frame_; }
  const PassState& pass_state() const { return pass_; }
  bool loading() const { return loading_slot_ >= 0 || queue_n_ > 0; }

  // Tile and event passability as the player sees it, in current-map
  // coordinates, following connections at the edges.
  bool player_can_pass(int x, int y, int d) const;
  // Finds the loaded map containing (x, y) (current-map coordinates).
  bool locate(int x, int y, int* slot, int* lx, int* ly) const;
  // Slot and index of an event by map and event id.
  bool find_event(int map_id, int event_id, int* slot, int* index) const;

  // People walking out of view (ExitWalk). While one is active, the event it
  // belongs to is drawn there instead of at its own position.
  const ExitWalk& exit_walk(int i) const { return exits_[i]; }
  bool event_walking_out(int slot, int ev) const;
  // GameState::followers[i]'s place on the map.
  const FollowerWalk& follower(int i) const { return walks_[i]; }

  // ScriptHost
  GameState& state() override { return *gs_; }
  const GameState& state() const { return *gs_; }
  bool switch_value(int id, int map_id, int event_id) override;
  void show_message(const char* text, bool keep_open) override;
  void show_choices(const char* const* items, int count, int cancel_value) override;
  bool message_busy() const override { return msg_.active; }
  int32_t character_value(int target, int field, int map_id, int event_id) override;
  bool set_event_position(int target, int mode, int x, int y, int dir, int map_id, int event_id) override;
  void force_move_route(int target, const uint8_t* route, size_t size, int map_id, int event_id) override;
  bool any_forced_route() const override;
  void erase_event(int map_id, int event_id) override;
  void set_player_transparent(bool on) override { player_.transparent = on; }
  bool request_transfer(int map_id, int x, int y, int dir, bool fade) override;
  bool transferring() const override { return fade_state_ != Fade::None; }
  int current_map() const override { return current_ >= 0 ? slots_[current_].map_id : 0; }
  void start_tone(int r, int g, int b, int gray, int frames) override;
  Pictures* pictures() override { return &gs_->pictures; }
  void show_animation(int target, int id, int map_id, int event_id) override;
  bool start_scroll(int dir, int tiles, int speed) override;
  void start_flash(int r, int g, int b, int a, int frames) override { fx_.start_flash(r, g, b, a, frames); }
  void start_shake(int power, int speed, int frames) override { fx_.start_shake(power, speed, frames); }
  const ScreenFx& screen_fx() const { return fx_; }
  static constexpr int kMaxAnims = 24;
  const MapAnim& map_anim(int i) const { return anims_[i]; }
  const AnimData& anim_data() const { return anim_data_; }
  Backdrop* backdrop() override { return current_ >= 0 ? &slots_[current_].backdrop : nullptr; }
  Script common_event(int id) override { return scripts_ ? scripts_->common_event(id) : Script{}; }
  Native native(int pack_id) const override { return scripts_ ? scripts_->native(pack_id) : Native::Unknown; }
  int32_t random(int32_t n) override;

  // Wild encounters (data.pak ENCT). A step in grass may raise one; the app
  // takes it and runs the battle.
  void set_encounter_data(const PackRecord& enct, const PackRecord& encm = {});
  const mon::Party& foe_team() const { return foe_team_; }
  // A battle with a roaming Pokémon (WildEncounter::roamer): `fresh` is what it
  // is when met for the first time, *out what the player faces.
  // The battle a grass step starts.
  static BattleRequest wild_request(const WildEncounter& e);
  void start_roamer_battle(int i, const mon::Pokemon& fresh, mon::Pokemon* out);
  void end_roamer_battle(int i, int decision, const mon::Pokemon& left);
  Encounters& encounters() { return encounters_; }
  bool take_wild_encounter(WildEncounter* out) {
    if (!wild_pending_) return false;
    wild_pending_ = false;
    *out = wild_;
    return true;
  }
  // Battles asked for by event scripts. The world waits (the calling event
  // with it) until finish_battle, which stores the outcome variable, gives
  // the event its result, heals after a battle that could be lost, and after
  // a loss that couldn't, starts over at the last Pokémon Center (or home).
  bool take_battle_request(BattleRequest* out) {
    if (battle_.kind == BattleRequest::Kind::None || battle_taken_) return false;
    battle_taken_ = true;
    *out = battle_;
    return true;
  }
  // Safari Zone game running here (GameState::safari_*).
  bool in_safari() const;
  void end_safari();
  bool battle_pending() const { return battle_.kind != BattleRequest::Kind::None; }
  void finish_battle(const BattleRequest& r, int decision);
  bool take_text_request(TextRequest* out) {
    if (!text_pending_ || text_taken_) return false;
    text_taken_ = true;
    *out = text_req_;
    return true;
  }
  void finish_text(const char* text);
  bool take_mart_request(MartRequest* out) {
    if (!mart_pending_ || mart_taken_) return false;
    mart_taken_ = true;
    *out = mart_req_;
    return true;
  }
  void finish_mart();
  // The artwork the player looks at in the gallery, or the starter in Oak's
  // ball, while its message (and the question with it) is up.
  bool artwork(uint16_t* body, uint16_t* head) const {
    if (!art_body_ || !msg_.active || msg_.serial - art_serial_ >= art_texts_) return false;
    *body = art_body_;
    *head = art_head_;
    return true;
  }
  const Quiz& quiz() const { return quiz_; }
  void set_sprite_facts(SpriteFacts* f) {
    sprite_facts_ = f;
    randomizer_.set_sprites(f);
  }
  const Randomizer& randomizer() const { return randomizer_; }
  bool take_game_request(GameRequest* out) {
    if (!game_pending_ || game_taken_) return false;
    game_taken_ = true;
    *out = game_req_;
    return true;
  }
  void accept_game() { game_accepted_ = true; }  // a card was sold, something was dyed; before finish_game
  void finish_game();
  // A PC (pbPokeCenterPC, or with own_pc() pbTrainerPC): handed out once its "booted up" message closes.
  bool take_pc_request() {
    if (!pc_pending_ || pc_taken_ || msg_.active) return false;
    pc_taken_ = true;
    return true;
  }
  bool own_pc() const { return pc_own_; }
  void finish_pc();
  // PokemonSelection.choose(min, max, canCancel): the party picker, handed
  // out once the event asks for it. finish_selection gets the chosen party
  // slots in order (n = 0: cancelled).
  // Seconds left on the event timer (Control Timer), or -1.
  int timer_seconds() const { return timer_ > 0 ? (timer_ + 59) / 60 : -1; }
  struct SelectionRequest {
    int min = 1, max = 6;
    bool can_cancel = false;
    uint8_t allowed = 0xFF;   // bit per party slot that qualifies
    bool fainted_ok = false;
  };
  // Tests from the exporter's choose_filter, joined by ";": T type, L minimum
  // level, S species, M move, P variable holding a personal id, E fully evolved.
  void land_on_open_tile();
  int random_species(bool legendaries);
  bool start_trade(Interpreter& in, int slot, uint32_t species, int level, int ability, const char* nickname,
                   const char* trainer, Value* ret);
  bool johto_call(Native id, int map_id, int event_id, const Value* a, int argc, Value* ret);
  bool wonder_trade(Interpreter& in, bool premium, Value* ret);
  // Goldenrod's art gallery (world_gallery.cpp).
  bool gallery_call(Interpreter& in, Native id, const Value* a, int argc, Value* ret);
  // The Battle Tower and the Battle Factory (world_frontier.cpp).
  bool frontier_call(Interpreter& in, Native id, int map_id, const Value* a, int argc, Value* ret);
  bool frontier_valid(const mon::Pokemon& p) const;
  void frontier_team(int count, int iv_low, int iv_high, int low_count, bool rentals);
  void frontier_level(mon::Pokemon* p, int level) const;
  bool frontier_pick(Interpreter& in, int step, uint8_t allowed, int count, bool can_cancel);
  void finish_frontier_pick(const int* slots, int n, Interpreter* owner);
  bool quiz_start(Interpreter& in, bool advanced, int rounds);
  void quiz_next(int choice);
  void quiz_typed(const char* text);
  void quiz_say(const char* text, bool reveal = false);
  void quiz_step();
  void quiz_pick();
  void quiz_ask();
  void quiz_answer(bool right);
  void show_ball_page();
  int highest_level() const;
  bool mon_matches(const char* filter, const mon::Pokemon& p) const;
  bool take_selection_request(SelectionRequest* out) {
    if (!sel_pending_ || sel_taken_ || msg_.active) return false;
    sel_taken_ = true;
    *out = sel_req_;
    return true;
  }
  void finish_selection(const int* slots, int n);
  // Sounds the events asked for (pbBGMPlay, Play ME, cries...), oldest first;
  // the app hands them to audio::Director (D-058). Keys are audio::sound_key.
  struct AudioCmd {
    enum class Kind : uint8_t { Bgm, BgmFade, BgmMemorize, BgmRestore, Me, MeStop, Se, Cry, DefaultSe, MapBgm, SurfBgm, BikeBgm, Bgs, BgsFade };
    Kind kind = Kind::Se;
    uint32_t key = 0;  // Cry: species id; DefaultSe: audio::Default
    int volume = 100, pitch = 100;
    int frames = 0;    // BgmFade, BgsFade
  };
  bool take_audio(AudioCmd* out) {
    if (audio_count_ == 0) return false;
    *out = audio_[audio_head_];
    audio_head_ = (audio_head_ + 1) % kMaxAudio;
    --audio_count_;
    return true;
  }
  // $PokemonGlobal.nextBattleBGM: set by an event before its battle, used
  // once (sound_key of a BGM; 0 = none).
  uint32_t take_next_battle_bgm() {
    const uint32_t k = next_battle_bgm_;
    next_battle_bgm_ = 0;
    return k;
  }
  bool restore_selection();  // PokemonSelection.restore; false if nothing was saved
  // Where pbStartOver goes when no Pokémon Center was visited (metadata home).
  void set_home(int map_id, int x, int y, int dir) {
    home_map_ = map_id;
    home_x_ = x;
    home_y_ = y;
    home_dir_ = dir;
  }
  void start_over();  // pbStartOver
  // A line to tap away, outside any event. Only while the player is free.
  void notice(const char* text) { say(text); }

  // Things the player does on the map outside of events (world_field.cpp,
  // D-072). use_field_item: an item picked in the Bag that acts here.
  static bool is_field_item(uint32_t item);
  void use_field_item(uint32_t item);
  void use_field_move();  // GameState::field_move
  // Repels and flutes act without closing the Bag: writes the message to show.
  static bool use_repel_or_flute(GameState& gs, uint32_t item, const char* item_name, char* msg, size_t cap);
  // Where to draw what the player surfs on (map pixels), or false.
  bool surf_base(int* px, int* py) const;
  int surf_bob() const { return (gs_->surfing || gs_->diving) && surf_pattern() >= 2 ? 1 : 0; }
  int surf_pattern() const { return static_cast<int>(frame_ % 90) * 2 / 45; }
  // Fishing: dots to show while waiting (-1 = not fishing), or a bite to
  // answer with A.
  int fishing_dots() const { return fish_ == Fish::Wait ? fish_t_ / 24 : fish_ == Fish::Bite ? 0 : -1; }
  bool fishing_bite() const { return fish_ == Fish::Bite; }
  bool call_native(Native id, Interpreter& in, const Value* args, int argc, Value* ret) override;
  void report_unsupported(const char* what, int code) override;

 private:
  enum class Fade { None, Out, In };

  int pick_slot(const bool* keep) const;
  // A slot with room for the map; frees maps that keep doesn't name. -1 if it doesn't fit.
  int take_slot(int map_id, const bool* keep);
  int load_slot(int map_id, const bool* keep);
  bool finish_slot(int idx, int map_id, Blob b, bool crc_checked);
  bool neighbour_offset(int map_id, int* dx, int* dy) const;
  void pump_loads();
  void cancel_loads();
  bool set_current_map(int map_id);
  void refresh_neighbours();
  void rebase_onto(int slot);
  void refresh_pages(MapSlot& s);
  void refresh_if_needed();  // Game_Map#refresh when switches/variables changed

  bool tile_passable(const MapSlot& s, int lx, int ly, int d, const PassState& pass, int self = -1) const;  // self: the event that asks
  bool tile_passable(const MapSlot& s, int lx, int ly, int d) const { return tile_passable(s, lx, ly, d, pass_); }  // Game_Map#passable? for the player
  bool passable_from_edge(int x, int y) const;
  bool over_trigger(const MapSlot& s, int ev) const;
  uint32_t terrain_at(int x, int y) const;
  int terrain_tag_at(int x, int y) const;
  void step_encounter();
  void step_daycare();
  void step_eggs();
  void step_hidden_map();
  void update_place();
  void dream_mirror();
  int path_direction(int x, int y, int goal) const;
  void finish_rocket_quest(uint32_t quest);
  int sale_value(const mon::Pokemon& p, const mon::Species& s) const;
  int contest_weight(const mon::Pokemon& p, int nerf) const;
  int contest_entry(uint32_t species, int level, int nerf);
  EncounterContext encounter_context();  // also sets up the current map's tables
  const char* mon_name(const mon::Pokemon& p) const;  // valid until the next call
  uint32_t evolve_half(int32_t species, bool body) const;

  void update_command(const PlayerInput& in);
  PlayerInput input_;  // this frame's, for Input.press? and Input.trigger?
  void move_generic(int dir);
  bool try_ledge(int dir);
  void begin_step(int dx, int dy);
  void update_move(int extra);
  void update_pattern();
  void update_bush_depth();
  void update_events();
  bool check_event_trigger_here(uint8_t triggers);
  bool check_event_trigger_touch(int dir);
  void start_event(MapSlot& s, int ev, bool lock);
  void after_rebase_if_needed();
  // Species from a script value: an id_number, a fusion id or a symbol hash.
  uint32_t species_from_value(const Value& v) const;
  // pbAddPokemon and friends. Returns false (with a message) if it cannot.
  bool give_pokemon(Interpreter& in, const Value& species, int level, bool announce, bool party_only, bool as_listed,
                    Value* ret);

  // Events as characters (world_events.cpp).
  void setup_page(MapSlot& s, int ev, int page);
  void update_event(int slot, int ev);
  void event_update_move(EventState& e);
  void event_update_pattern(EventState& e);
  bool event_can_move(const MapSlot& s, int ev, int dir) const;
  bool event_can_move_from(const MapSlot& s, int ev, int x, int y, int dir) const;
  bool event_sees_player(const MapSlot& s, int ev) const;
  bool check_trigger_from_distance();
  void update_event_body(int slot, int ev);
  bool event_move(int slot, int ev, int dir, bool turn_enabled);
  void event_turn(EventState& e, int dir);
  void event_jump(int slot, int ev, int dx, int dy);
  void event_moveto(EventState& e, int x, int y);
  void event_touch_player(MapSlot& s, int ev, int x, int y);
  void event_autonomous_move(int slot, int ev);
  int dir_toward_player(const MapSlot& s, const EventState& e, bool away, bool* tie) const;
  // Runs move route commands until one takes time (Game_Character#move_type_custom).
  void run_route(int slot, int ev);  // ev -1 = player
  void end_forced_route(RouteState& r);
  int8_t alloc_route(const uint8_t* route, size_t size);
  void player_route_move(int dir);

  // Walks out of view (world_events.cpp).
  bool outside_pc_view(const MapSlot& s, const EventState& e, bool outward) const;
  bool can_walk_on(const ExitWalk& w) const;
  bool at_way_out(const ExitWalk& w) const;
  ExitWalk* begin_exit(int slot, int ev, const EventState& e);
  void event_route_ended(int slot, int ev);
  void event_vanished(int slot, int ev, const EventState& before);
  void drop_exit(int slot, int ev);
  void update_exits();
  void clear_exits() {
    for (ExitWalk& w : exits_) w = ExitWalk{};
  }

  // Followers (world_followers.cpp).
  void add_follower(int event, uint32_t name, int common_event);
  void remove_follower(int i);
  void remove_followers(bool back);  // back: their events stand on the map again
  int find_follower(uint32_t name) const;
  void hide_followers_at_home(MapSlot& s);  // their events, on a map just loaded
  void place_followers(bool restore);       // at once: after a transfer, or where they were saved
  void follow();                            // the player starts a step
  void step_follower(FollowerWalk& w, int x, int y, int speed);
  void turn_followers();
  void update_followers();
  bool open_to_follower(int x, int y) const;
  bool talk_to_follower();
  FollowerWalk walks_[GameState::kFollowers];

  // Interpreters (world_script.cpp).
  void update_interpreters();
  void run(Interpreter& in);
  void start_parallel(MapSlot& s, int ev);
  void stop_parallels(int slot);
  void check_autorun();
  void unlock_main_event();
  void begin_message(Interpreter* owner);
  int resolve_target(int target, int map_id, int event_id, int* slot, int* ev);
  void advance_tone();

  // League rematches (world_league.cpp).
  bool league_ranks() const;
  bool league_menu(Interpreter& in, Value* ret);
  int league_rank(int choice) const;
  bool unlock_league_rank(Interpreter& in);
  bool league_battle(Interpreter& in, uint32_t type, const char* name, int rank, const char* speech, Value* ret);
  mon::Party foe_team_;

  // Weather and roaming Pokémon (world_weather.cpp).
  void set_weather(int type, int power);
  void check_map_change();
  bool is_roaming(int i) const;
  void roam();
  const char* roamer_map_name(int i);
  bool meet_roamer(int type, WildEncounter* e);
  void track_roamers();
  int weather_map_ = 0;           // the map the weather was last set for
  bool weather_defined_ = false;  // it has weather of its own
  char weather_name_[64] = {};
  MapSlot slots_[kMaxSlots];
  ExitWalk exits_[kMaxExitWalks];
  int current_ = -1;
  int dark_checked_ = 0;  // the map update_place looked at last
  PackSource* source_ = nullptr;
  const TerrainTable* terrain_ = nullptr;
  GameState* gs_ = nullptr;
  uint32_t gs_revision_ = 0;
  uint32_t generation_ = 0;
  Player player_;
  PassState pass_;
  uint32_t frame_ = 0;
  bool step_started_ = false;
  Encounters encounters_;
  int enc_map_ = -1;
  Randomizer randomizer_;
  WildEncounter wild_;
  bool wild_pending_ = false;
  BattleRequest battle_;
  bool battle_taken_ = false;
  BattleRules rules_;
  // $PokemonTemp.waitingTrainer: spotted the player together with another one,
  // whose event (queued_) runs next and starts the battle with both.
  BattleRequest waiting_;
  int queued_ = 0;
  TextRequest text_req_;
  bool text_pending_ = false, text_taken_ = false;
  MartRequest mart_req_;
  bool mart_pending_ = false, mart_taken_ = false;
  Interpreter* mart_owner_ = nullptr;
  GameRequest game_req_;
  bool game_pending_ = false, game_taken_ = false;
  Interpreter* game_owner_ = nullptr;
  // chooseBall: the balls in the Bag, a page at a time.
  static constexpr int kMaxBalls = 40, kBallPage = 7;
  uint32_t balls_[kMaxBalls] = {};
  const char* ball_ask_ = "";
  int ball_n_ = 0, ball_at_ = -1, ball_var_ = 0;
  // pointsMart: the variable with the points, and the money put aside.
  int points_var_ = 0;
  uint16_t art_body_ = 0, art_head_ = 0;
  uint32_t art_serial_ = 0, art_texts_ = 1;  // the first MessageView::serial with it, and how many
  int stats_species_ = 0;
  int frontier_step_ = 0, frontier_slot_ = -1;  // what a party pick is for
  mon::Party frontier_party_;  // the party while a picker shows another, or during a battle
  int32_t purse_ = 0;
  Quiz quiz_;
  SpriteFacts* sprite_facts_ = nullptr;
  int ch_var_ = -1;  // \\ch[variable, ...]: gets the choice
  bool pc_own_ = false;
  bool pc_pending_ = false, pc_taken_ = false;
  Interpreter* pc_owner_ = nullptr;
  bool sel_pending_ = false, sel_taken_ = false;
  const uint32_t* list_items_ = nullptr;  // pbChooseItemFromList: what was offered
  int list_n_ = 0, list_var_ = -1, list_cancel_ = 0;
  // relearnMove: the moves on offer, the page shown and the move picked.
  static constexpr int kRelearnMax = 60, kRelearnPage = 10;
  bool give_egg(Interpreter& in, uint32_t species, Value* ret);
  bool keep_egg(Interpreter& in, const mon::Pokemon& egg, Value* ret);
  int relearnable(const mon::Pokemon& p, uint16_t* out, int cap) const;
  void show_relearn_page();
  uint16_t relearn_[kRelearnMax] = {};
  int relearn_n_ = 0, relearn_at_ = -1;  // -1: not asking
  uint16_t relearn_move_ = mon::kNone16;
  int tutor_slot_ = -1;   // the Pokémon a move tutor teaches
  int timer_ = -1;        // $game_system.timer in frames, -1 = off
  SelectionRequest sel_req_;
  int sel_var_ = 0, sel_name_var_ = 0;  // pbChoosePokemon's variables; 0 = PokemonSelection
  Interpreter* sel_owner_ = nullptr;
  void push_audio(const AudioCmd& c) {
    if (audio_count_ >= kMaxAudio) return;
    audio_[(audio_head_ + audio_count_++) % kMaxAudio] = c;
  }
  static constexpr int kMaxAudio = 16;
  AudioCmd audio_[kMaxAudio];
  int audio_head_ = 0, audio_count_ = 0;
  uint32_t next_battle_bgm_ = 0;
  Interpreter* text_owner_ = nullptr;
  char text_result_[48] = {};
  // pbNicknameAndStore for a gift: after its "obtained" message, the question
  // (Ask), then the keyboard (Type). gift_ is its party slot.
  enum class Gift : uint8_t { None, Obtained, Ask, Type };
  Gift gift_state_ = Gift::None;
  int gift_ = -1;
  bool gift_hatched_ = false;  // it hatched while walking: no event waits
  bool continue_gift(int choice);
  bool text_number_ = false;  // Input Number: the event gets an integer
  Interpreter* battle_owner_ = nullptr;
  int home_map_ = 0, home_x_ = 0, home_y_ = 0, home_dir_ = 2;
  bool start_over_pending_ = false;  // transfer once the start-over message closes
  int no_revive_page_ = 0;           // which line of handle_no_reviving_defeat is up, 0 = none
  void say_start_over();
  int poison_steps_ = 0;
  void step_poison();
  void step_autosave();
  Interpreter* after_start_over_ = nullptr;
  bool after_start_over_result_ = false;
  bool trainer_battle(Interpreter& in, BattleRequest r, Value* ret);
  void battle_rule(const Value* args, int argc);
  void add_second_wild(int type, const EncounterContext& c, WildEncounter* e);
  int other_trainer_watching() const;
  bool request_battle(Interpreter& in, const BattleRequest& r, Value* ret);
  void heal_party();
  void heal(mon::Party* party, bool revive) const;
  void heal_after_loss();

  // The slots' shared memory, and each slot's part of it.
  struct Room {
    size_t at = 0, size = 0;
  };
  uint8_t* mem_ = nullptr;
  size_t mem_bytes_ = 0;
  Room room_[kMaxSlots];

  // Background neighbour loading.
  static constexpr int kMaxQueue = 8;
  int loading_slot_ = -1, loading_map_ = 0;
  int queue_[kMaxQueue] = {};
  int queue_n_ = 0;
  bool repacked_ = false;  // the neighbours were moved together once for this map
  int failed_[kMaxQueue] = {};
  int failed_n_ = 0;

  // Field actions: what the message on screen leads to when it closes.
  enum class Field : uint8_t {
    None, EscapeRope, SweetScent, Nothing, RepelAsk, RepelPick, SurfAsk, SurfGo, StrengthTell, StrengthAsk,
    StrengthUsed, FishBattle, DiveAsk, DiveGo, SurfaceAsk, SurfaceGo, SafariBell, SafariOver, WaterfallAsk, WaterfallGo, Favorite, Radar,
    SleepAsk, Slept, KeystoneMoves, KeystoneFull, KeystoneAsk, KeystoneWhisper, KeystoneAlmost, DebuggerWarn, DebuggerAsk,
    FlyGo, DigAsk
  };
  // The Poké Radar ($PokemonTemp.pokeradar), world_radar.cpp.
  struct Radar {
    static constexpr int kRings = 4;
    struct Grass {
      int16_t x, y;
      uint8_t ring, rarity;  // 0 rustles, 1 shakes hard, 2 sparkles
    };
    bool on = false, repel = false;  // repel: it switched the Repel on (tempRepel)
    uint32_t species = 0;            // the chain's
    int level = 0, chain = 0;
    Grass grass[kRings] = {};
    int grass_n = 0;
  };
  Radar radar_;
  void use_radar();
  void cancel_radar();
  void step_radar();
  void shake_grass(bool tell);
  int radar_unseen(int type) const;
  const Radar::Grass* shaking_grass() const;
  bool radar_encounter(int type, WildEncounter* e);
  void radar_battle_over(uint32_t species, int level, int decision);
  void sleep_for(int hours);  // useSleepingBag
  void say(const char* text, Field then = Field::None);
  void ask(const char* text, Field then);
  void field_closed(int choice);
  void fly_away();
  GameState::FieldMove field_move_;
  bool step_safari();      // true when the game just ended
  void leave_safari();
  bool field_action();     // the action button with no event in front
  bool try_surf();
  bool try_dive();     // pbDive
  bool try_waterfall();
  void climb_waterfall();
  MapAnim* new_anim(int id, int height);
  void animate_tile(int id, int slot, int x, int y, int height);
  int anim_length(int id) const;  // in frames, 0 = it isn't in the pack
  void update_anims();
  void update_view();
  uint32_t flag_card(const char* species) const;
  bool sell_cards(Interpreter& in, int price, uint32_t only = 0);
  bool wear_call(Interpreter& in, Native id, const Value* a, int argc, Value* ret);
  bool open_wear(Interpreter& in, Interpreter::Await how);
  void stock_tag(uint32_t tag);
  void stock_item(uint32_t id);
  const char* outfit_name(WearKind kind, uint32_t id) const;
  void step_effects(int slot, int x, int y, bool is_player);
  void begin_slide();
  void continue_slide();
  int flow_at(int x, int y) const;
  void step_sound();
  bool try_surface();  // pbSurfacing
  void go_under(bool down);
  void ask_strength();
  void push_boulder(int map_id, int event_id);  // pbPushThisBoulder
  void start_surfing();
  bool try_end_surf(int dir);
  void jump_one(int dir);
  void toggle_bike();
  void set_bicycle(bool on);
  void start_fishing(int rod);
  void update_fishing(bool press);
  void update_repel();
  bool wild_battle(int enc_type);  // pbEncounter
  int mon_with_move(uint32_t move) const;  // get_pokemon_with_move, or -1
  int badge_count() const;
  enum class Fish : uint8_t { None, Wait, Bite };
  Field field_ = Field::None;
  Fish fish_ = Fish::None;
  int fish_t_ = 0, fish_len_ = 0, fish_rod_ = 0;
  uint32_t field_items_[4] = {};
  bool game_accepted_ = false;
  uint32_t smashed_with_ = 0;  // the field move just used on an event
  struct { int8_t slot = -1; int16_t ev = 0; uint32_t generation = 0; } smashing_;  // it goes once its route ends
  bool surf_jump_ = false, surf_ending_ = false;
  int surf_x_ = 0, surf_y_ = 0;
  ScreenFx fx_;
  AnimData anim_data_;
  MapAnim anims_[kMaxAnims];
  bool ledge_hop_ = false;  // dust where it ends
  enum class Slide : uint8_t { None, Ice, Current, Fall };
  Slide slide_ = Slide::None;
  int slide_dir_ = 0;
  bool slide_off_ = false;  // Fall: past its first step
  int last_map_ = 0;

  Fade fade_state_ = Fade::None;
  int fade_t_ = 0;
  int pending_map_ = 0, pending_x_ = 0, pending_y_ = 0, pending_dir_ = 0;

  char status_[96] = "";
  uint32_t status_frame_ = 0;

  // Events
  const ScriptData* scripts_ = nullptr;
  const mon::MonData* mons_ = nullptr;
  Interpreter main_;
  uint8_t main_buf_[kMainScriptBytes];
  Interpreter parallel_[kMaxParallel];
  static constexpr int kMaxCommonParallel = 4;
  Interpreter common_parallel_[kMaxCommonParallel];  // common events that run while their switch is on
  uint8_t parallel_slot_[kMaxParallel] = {};
  int16_t parallel_ev_[kMaxParallel] = {};
  uint32_t parallel_gen_[kMaxParallel] = {};
  bool parallel_used_[kMaxParallel] = {};
  uint8_t route_pool_[kRoutePool][kRouteBytes];
  bool route_used_[kRoutePool] = {};
  MessageState msg_;
  Interpreter* msg_owner_ = nullptr;
  Interpreter* running_in_ = nullptr;
  bool pending_fade_ = true;
  bool arrived_ = false;  // a transfer put the player on (arrived_x_, arrived_y_)
  int arrived_x_ = 0, arrived_y_ = 0;
  bool pending_land_ = false;  // fallThrough: the nearest open tile after the transfer
  mon::Pokemon door_pick_;     // Sealed Chamber: going into a door
  bool pending_dive_ = false;  // pbTransferUnderwater
  bool pending_surf_ = false;  // pbTransferSurfing: on the water after the transfer
  int tone_[4] = {}, tone_target_[4] = {}, tone_frames_ = 0;
  uint32_t rng_ = 0x12345678u;
  uint32_t reported_[32] = {};  // unsupported-command reports already shown (hashes)
  int reported_n_ = 0;
};

}  // namespace pif::world
