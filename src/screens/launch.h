#pragma once
#include <cstddef>
#include <cstdint>

#include "screens/common.h"
#include "screens/options.h"
#include "screens/save_menu.h"
#include "ui/screen.h"
#include "world/game_state.h"
#include "world/save.h"

// The launch screen, save slots and credits (D-061). The launch screen is
// the bottom of the stack at start-up: Options, Credits and the slot list
// are pushed over it and hand control back when they close. The top screen
// shows the logo from data.pak over a pair of fusions.
namespace pif::screens {

// What the launch screens ask of the app.
class LaunchHost {
 public:
  virtual ~LaunchHost() = default;
  enum class Music : uint8_t { Title, Credits };
  virtual void launch_music(Music m) = 0;
  // Removes the slot's save files; false if any is left.
  virtual bool delete_slot(int slot) = 0;
  // Options closed: store them when changed.
  virtual void options_closed(bool changed) = 0;
  // "Version 1.4.0 is out: tap to update" while an update is available (C5), else null.
  virtual const char* update_label() { return nullptr; }
};

// What the slot list knows about one save file.
struct SlotInfo {
  enum class State : uint8_t { Empty, Ok, Damaged };
  State state = State::Empty;
  bool from_backup = false;  // the main file was damaged; the backup loaded
  char player[16] = {};
  char location[48] = {};
  int badges = 0, owned = 0, party = 0;
  uint32_t seconds = 0;
  const char* mode = "";
  const char* difficulty = "";
  bool new_game_plus = false;  // its Pokémon can start another game
  char problem[64] = {};  // why a damaged slot could not load

  void fill(const world::GameState& gs, const char* location);
  SaveSummary summary() const;
};

// Random fusion pairs from the sprite pack, revealed row by row at 1x.
class FusionShowcase {
 public:
  void init(ui::SpriteSource* sprites, int max_species, uint32_t seed, bool need_artist);
  // Picks a new pair every `period` frames; call once a frame.
  void tick(int period);
  // The n-th sprite of the current set at (x, y), 96 x 96 at 1x.
  void draw(ui::Painter& p, int n, int x, int y, bool mirror, float depth) const;
  // Fills body/head of the n-th sprite; false while none is loaded.
  bool current(int n, uint16_t* body, uint16_t* head) const;
  static constexpr int kCount = 2;

 private:
  uint32_t next_rand();
  bool pick(int n);
  ui::SpriteSource* sprites_ = nullptr;
  int max_species_ = 151;
  uint32_t rng_ = 1;
  bool need_artist_ = false;
  uint16_t body_[kCount] = {}, head_[kCount] = {};
  bool ok_[kCount] = {};
  int frame_ = 0, reveal_ = 0;
};

// The top screen behind the launch and slot screens: dark field, logo, fusions.
void draw_title_top(ui::Painter& p, const FusionShowcase& show, int frame);

class SlotScreen : public ui::Screen {
 public:
  enum : ui::Id { kSlot0 = 1, kBackId = 10, kDeleteId, kConfirmYes, kConfirmNo };
  enum class Choice : uint8_t { None, Continue, NewGame };

  // slots: world::kSaveSlots entries, updated in place when one is deleted.
  // note: shown above the slots (e.g. "All slots are in use"), may be "".
  void open(SlotInfo* slots, LaunchHost* host, const FusionShowcase* show, const char* note);
  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;
  Choice choice() const { return choice_; }
  int slot() const { return slot_; }
  static ui::Rect card_rect(int i) { return rect_of(8, 26 + i * 58, 304, 54); }

 private:
  enum class Ask : uint8_t { None, Delete, Replace };
  void draw_card(ui::Painter& p, int i, ui::Rect r) const;
  SlotInfo* slots_ = nullptr;
  LaunchHost* host_ = nullptr;
  const FusionShowcase* show_ = nullptr;
  char note_[80] = {};
  bool deleting_ = false;
  Ask ask_ = Ask::None;
  int ask_slot_ = 0;
  Choice choice_ = Choice::None;
  int slot_ = 0;
  int frame_ = 0;
  MessageOverlay msg_;
};

class CreditsScreen : public ui::Screen {
 public:
  enum : ui::Id { kBackId = 1, kPauseId };
  static constexpr int kLineH = 16;
  static constexpr int kMaxLines = 480;
  static constexpr size_t kMaxBytes = 20 * 1024;

  // game: the game's own credits (data.pak CRED), or nullptr when the pack
  // has none. The port's own credits follow them.
  void open(const char* game, size_t len, ui::SpriteSource* sprites, int max_species, uint32_t seed,
            LaunchHost* host);
  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;
  int line_count() const { return lines_; }
  const char* line(int i) const { return i >= 0 && i < lines_ ? line_[i] : ""; }
  int scroll() const { return scroll_; }
  bool paused() const { return paused_; }

 private:
  void add_text(const char* s, size_t len);
  int max_scroll() const { return lines_ * kLineH; }
  char text_[kMaxBytes] = {};
  size_t used_ = 0;
  const char* line_[kMaxLines] = {};
  int lines_ = 0;
  int first_text_ = 0;
  int scroll_ = 0, frame_ = 0, last_touch_y_ = -1;
  bool paused_ = false;
  FusionShowcase show_;
  ui::SpriteSource* sprites_ = nullptr;
  LaunchHost* host_ = nullptr;
};

// The port's own credits, shown after the game's (and alone if the packs
// have no CRED record). Lines as in CRED: "<s>" splits a line in two.
extern const char* const kPortCredits;
// Used when data.pak has no CRED record (packs from before D-061).
extern const char* const kFallbackGameCredits;

class LaunchScreen : public ui::Screen {
 public:
  enum : ui::Id { kStartId = 1, kContinueId, kNewId, kSlotsId, kOptionsId, kCreditsId, kUpdateId, kPlusId };
  enum class Choice : uint8_t { None, Continue, NewGame, NewGamePlus, Update };

  struct Setup {
    SlotInfo* slots = nullptr;  // world::kSaveSlots entries
    int last_slot = 0;          // Options::last_slot
    LaunchHost* host = nullptr;
    world::Options* options = nullptr;
    OptionsScreen* options_screen = nullptr;
    SlotScreen* slot_screen = nullptr;
    CreditsScreen* credits_screen = nullptr;
    const char* credits = nullptr;  // data.pak CRED, may be null
    size_t credits_len = 0;
    ui::SpriteSource* sprites = nullptr;
    int max_species = 151;
    uint32_t seed = 1;
    const char* version = "";
  };
  void open(const Setup& s);
  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;
  ui::Screen* next() override { return next_; }
  Choice choice() const { return choice_; }
  int slot() const { return slot_; }
  bool on_title() const { return !menu_; }
  // The slot Continue would load, or -1 when no save loads.
  int continue_slot() const;
  int first_empty_slot() const;
  // The save New Game+ would start from, or -1 when no League was won yet.
  int plus_slot() const;

 private:
  enum class Child : uint8_t { None, Options, Slots, Credits };
  Setup s_;
  bool menu_ = false;
  bool plus_ = false;  // the slot list is up for New Game+
  Child child_ = Child::None;
  ui::Screen* next_ = nullptr;
  Choice choice_ = Choice::None;
  int slot_ = 0;
  int frame_ = 0;
  FusionShowcase show_;
};

}  // namespace pif::screens
