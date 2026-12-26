#pragma once
#include <3ds.h>
#include <citro2d.h>

#include <cstdint>

#include "app/battle_art.h"
#include "app/battler_cache.h"
#include "audio/backend_3ds.h"
#include "audio/director.h"
#include "audio/pack.h"
#include "app/message_box.h"
#include "app/painter_c2d.h"
#include "app/anim_layer.h"
#include "app/backdrop_layer.h"
#include "app/look_layer.h"
#include "app/picture_layer.h"
#include "app/tint_layer.h"
#include "app/weather_layer.h"
#include "core/arena.h"
#include "gfx/sprites.h"
#include "gfx/tilemap.h"
#include "mon/mon_data.h"
#include "mon/sprite_pack.h"
#include "battle/session.h"
#include "mon/evolution.h"
#include "mon/trainers.h"
#include "screens/battle.h"
#include "screens/choice.h"
#include "screens/evolution.h"
#include "screens/hatch.h"
#include "screens/trade.h"
#include "screens/pokedex.h"
#include "screens/bag.h"
#include "screens/character.h"
#include "screens/dock.h"
#include "screens/keyboard.h"
#include "screens/games.h"
#include "screens/hall_of_fame.h"
#include "screens/mart.h"
#include "screens/options.h"
#include "screens/selection.h"
#include "screens/start_menu.h"
#include "screens/town_map.h"
#include "screens/randomizer.h"
#include "screens/trainer_card.h"
#include "screens/wear.h"
#include "screens/storage.h"
#include "screens/party.h"
#include "screens/pc.h"
#include "screens/ready_menu.h"
#include "screens/launch.h"
#include "screens/save_menu.h"
#include "screens/summary.h"
#include "ui/screen.h"
#include "ui/touch.h"
#include "ui/ui.h"
#include "world/charset.h"
#include "world/game_state.h"
#include "world/new_game.h"
#include "world/randomizer.h"
#include "world/script.h"
#include "world/terrain.h"
#include "world/save.h"
#include "world/world.h"

namespace pif::app {

// Reads map packs from the SD card into a world slot's arena. Background
// reads (neighbour maps) run on a worker thread, which also verifies the CRC,
// so the frame loop never blocks on the SD card.
class SdPackSource : public world::PackSource {
 public:
  bool start_worker();
  void stop_worker();

  world::Blob read_map(int map_id, Arena& arena) override;
  size_t map_bytes(int map_id) override;
  void begin_read(int map_id, Arena& arena) override;
  Poll poll(world::Blob* out, bool* crc_checked) override;
  void wait() override;

 private:
  static void worker_main(void* arg);

  Thread thread_ = nullptr;
  LightEvent request_{}, done_{};
  volatile bool quit_ = false;
  volatile int state_ = 0;  // 0 idle, 1 reading, 2 finished
  int req_map_ = 0;
  Arena* req_arena_ = nullptr;
  world::Blob result_;
  bool result_ok_ = false;
};

// The Bag, Pokédex and PC as battles and the evolution scene see them.
class GamePeer : public battle::Peer, public screens::DexSink {
 public:
  void init(world::GameState* gs, const world::ScriptData* scripts, int nb) {
    gs_ = gs;
    scripts_ = scripts;
    nb_ = nb;
  }
  bool has_item(uint32_t item) override { return gs_->item_quantity(item) > 0; }
  int quantity(uint32_t item) override { return gs_->item_quantity(item); }
  void consume_item(uint32_t item) override { gs_->add_item(item, -1); }
  void return_item(uint32_t item) override { gs_->add_item(item, 1); }
  const char* item_name(uint32_t item) override {
    const char* n = scripts_ ? scripts_->item_name(item) : nullptr;
    return n ? n : "item";
  }
  bool owned(uint32_t species) override { return gs_->dex_owned(species); }
  int owned_count() override { return gs_->dex_owned_count(); }
  bool storage_full() override {
    return gs_->party.count >= mon::kPartySize && gs_->pc_count() >= world::GameState::kBoxSize * world::GameState::kBoxes;
  }
  void set_seen(uint32_t species) override { gs_->set_dex_seen(species); }
  void set_owned(uint32_t species) override { gs_->set_dex_owned(species); }
  bool has_pokedex() override { return gs_->has_pokedex; }
  int store_pokemon(const mon::Pokemon& p) override { return gs_->store_pokemon(p); }
  int party_size() override { return gs_->party.count; }
  bool swap_into_party(int index, const mon::Pokemon& p) override { return gs_->swap_party_to_pc(index, p); }
  void ghost_fainted() override {  // updateSpirits: the Odd Keystone gathers them
    if (has_item(symbol_hash("ODDKEYSTONE")) && gs_->variable(252) < 108) gs_->set_variable(252, gs_->variable(252) + 1);
  }
  bool keep_or_release() override { return gs_->on_trip(); }
  bool release_for(int index, const mon::Pokemon& p) override {
    if (index < 0 || index >= gs_->party.count) return false;
    gs_->party.mons[index] = p;
    gs_->touch();
    return true;
  }

 private:
  world::GameState* gs_ = nullptr;
  const world::ScriptData* scripts_ = nullptr;
  int nb_ = 0;
};

// The overworld scene: player movement, events run by the interpreter
// (messages, choices, move routes, warps), seamless connections, drawn with
// RMXP's per-row priority layering.
class Overworld : public screens::SaveSink, public screens::LaunchHost, public screens::UpdateHost {
 public:
  // Packs on the SD card win; otherwise a bundled CIA's RomFS (make cia-bundled).
  static constexpr const char* kSdPackDir = "sdmc:/3ds/pif3ds/packs";
  static constexpr const char* kRomfsPackDir = "romfs:/packs";
  static inline const char* pack_dir = kSdPackDir;
  // Save slots live here: game.sav, game2.sav, game3.sav (D-061).
  static constexpr const char* kSaveDir = "sdmc:/3ds/pif3ds";
  static constexpr int kMaxMaps = 1024;
  // For the current map and its neighbours. The most any map needs is 11 MB
  // (Kindle Road, 559, `make map-check`); the rest is for gaps between them (D-108).
  static constexpr size_t kMemoryBytes = 13u << 20;

  // world_mem: kMemoryBytes, 16-byte aligned; data_arena holds data.pak for
  // the lifetime of the scene. Returns false if no packs were found.
  bool init(void* world_mem, Arena& data_arena);
  void shutdown();
  void update(uint32_t keys_down, uint32_t keys_held);
  void draw_top(C3D_RenderTarget* target, uint32_t time_ms);
  void draw_bottom(C3D_RenderTarget* target);
  const char* status() const { return status_; }
  // Quit game from the START menu (D-057): main leaves its loop.
  bool wants_exit() const { return wants_exit_; }
  bool show_perf() const { return options_.show_perf != 0; }
  static constexpr const char* kOptionsPath = "sdmc:/3ds/pif3ds/options.dat";
  // SaveSink: the save card's Save button.
  bool save_game() override;
  bool save_game_at(int map_id, int x, int y, int dir, bool quiet = false);
  void autosave();
  int autosave_note_ = 0;  // frames left of "Game saved"
  bool autosaved_ = false;
  // LaunchHost: the launch screen's music, slot deletion and options.
  void launch_music(Music m) override;
  bool delete_slot(int slot) override;
  const char* update_label() override;
  void check_updates() override;
  const char* update_status() override;
  // The player chose to update from the launch screen: main leaves its loop and installs.
  bool wants_update() const { return wants_update_; }
  void options_closed(bool changed) override;

 private:
  struct DrawItem {
    int z;
    uint8_t order;  // tiles 0, events 1, player 2: creation order breaks z ties
    uint8_t kind;   // 0 tile row, 1 event, 2 player, 3 someone walking out
    uint8_t slot;
    uint8_t prio;
    int16_t index;  // row or event index
  };
  static constexpr int kMaxItems = 768;
  // Texture rows (512 texels wide) swizzled per frame for neighbour maps.
  static constexpr int kUploadRowsPerFrame = 64;

  void sync_slots();
  void start_on(int index);
  int read_dir(uint32_t down, uint32_t held);
  void refresh_text();
  bool anim_place(const world::MapAnim& a, const world::MapAnimInfo& info, int cam_x, int cam_y, int* x, int* y, int* z) const;
  void draw_event(const world::MapSlot& s, int slot, int ev, int cam_x, int cam_y, uint32_t time_ms) const;
  void update_clock();
  void draw_darkness();
  void draw_quiz();
  void draw_picture(uint16_t body, uint16_t head, bool hidden);
  C3D_Tex dark_tex_{};
  int dark_tex_radius_ = -1;   // what dark_tex_ holds
  float dark_radius_ = 0;      // pixels lit around the player
  void draw_tone(int r, int g, int b);
  void update_ui(uint32_t down, uint32_t held);
  void debug_add_pokemon();
  // Battles (M6d): a grass encounter or an event's battle request opens the
  // battle screen; afterwards evolutions run, then the world gets the result.
  bool start_battle(const world::BattleRequest& request);
  bool make_wild(uint32_t species, int level, mon::Pokemon* out);
  void name_trainer(battle::Trainer* out, uint32_t type, const char* name, const char* type_name) const;
  bool find_trainer(uint32_t type, const char* name, int version, mon::TrainerInfo* out) const;
  int make_team(const mon::TrainerInfo& t, int force_level, mon::Pokemon* out);
  void equip_trainer(const mon::TrainerInfo& t, const char* end_speech, battle::Trainer* out);
  bool ready_partner(battle::Trainer* out);
  void after_battle();
  static uint32_t placeholder_species(void* self, int variable);
  // M7: the start-up screen, menus and text entry.
  enum class Phase : uint8_t { Title, Naming, Playing };
  void play_vehicle_music(audio::Default which);
  void after_screens();  // the stack just emptied: act on what the screens chose
  void begin_play(int map_id, int x, int y, int dir);
  void scan_slots();
  void open_launch();
  void reset_state();
  bool dock_enabled() const;
  void open_party();
  void draw_minimap(const ui::Rect& area);
  void open_start_menu();
  void after_start_menu();
  void load_options();
  void store_options();
  // Audio (D-058): world and battle sounds to the director, map music.
  void pump_audio();
  void start_battle_music(const world::BattleRequest& r);

  SdPackSource source_;
  // Pokémon data, battler sprites and the bottom-screen UI (docs/TOUCH_UI.md).
  mon::MonData mons_;
  mon::SpritePack sprite_pack_;
  // A sprite someone drew has an artist; generated ones don't.
  struct PackFacts : world::SpriteFacts {
    const mon::SpritePack* pack = nullptr;
    bool drawn(uint16_t body, uint16_t head) const override { return pack->author(body, head) != nullptr; }
    const char* artist(uint16_t body, uint16_t head) const override { return pack->author(body, head); }
    const char* exhibit(const char* name, uint32_t seed, int want, uint16_t (*out)[2]) const override {
      return pack->exhibit(name, seed, want, out);
    }
  } sprite_facts_;
  BattlerCache battlers_;
  C2dPainter painter_;
  ui::TouchTracker touch_;
  ui::InputFrame frame_;
  ui::Ui ui_;
  ui::BottomStack stack_;
  screens::SummaryScreen summary_;
  screens::ChoicePanel choice_;
  screens::BattleScreen battle_screen_;
  screens::EvolutionScreen evo_screen_;
  screens::HatchScreen hatch_scr_;
  screens::TradeScreen trade_scr_;
  mon::Pokemon traded_;  // what the player gave, for trade_scr_
  char trader_[48] = {};
  screens::PokedexScreen dex_scr_;
  mon::DexPack dex_pack_;
  BattleArtLayer battle_art_{&battlers_};
  static void dex_cry(uint32_t species, void* self);
  static ui::Screen* caught_page(const mon::Pokemon& p, void* self);
  static void hatch_sound(screens::HatchScreen::Sound s, void* user);
  static void trade_sound(screens::TradeScreen::Sound s, void* user);
  screens::FusionScreen fusion_scr_;
  battle::BattleSession session_;
  screens::PartyScreen party_scr_;
  screens::BagScreen bag_scr_;
  screens::QuestLogScreen quest_scr_;
  screens::ReadyMenuScreen ready_scr_;
  screens::HatScreen hat_scr_;
  screens::SaveScreen save_scr_;
  screens::LaunchScreen launch_;
  screens::SlotScreen slot_scr_;
  screens::CreditsScreen credits_scr_;
  screens::HallOfFameScreen hall_scr_;
  screens::SlotInfo slots_[world::kSaveSlots];
  int slot_ = 0;  // the save slot being played
  const char* credits_text_ = nullptr;  // data.pak CRED
  size_t credits_len_ = 0;
  screens::KeyboardScreen keyboard_;
  screens::CharacterScreen character_;
  bool carried_ = false;  // New Game+: state_ holds an earlier game's Pokémon
  screens::RandomizerScreen randomizer_scr_;
  screens::MartScreen mart_scr_;
  screens::SlotMachineScreen slot_machine_;
  screens::VoltorbFlipScreen voltorb_flip_;
  WeatherLayer weather_;
  PictureLayer pictures_;
  LookLayer looks_;
  BackdropLayer backdrops_;
  TintLayer tint_;
  AnimLayer anims_;
  PackRecord game_art_;  // data.pak GART
  screens::PcScreen pc_menu_scr_;
  screens::StorageScreen pc_scr_;
  screens::BagScreen pc_bag_scr_;  // the PC's own, to give a Pokémon an item
  screens::SelectionScreen sel_scr_;
  screens::StartMenuScreen start_menu_;
  screens::CardScreen card_scr_;
  screens::TownMapScreen town_map_;
  bool cards_for_world_ = false, wear_for_world_ = false;
  screens::WearScreen wear_scr_;
  screens::OptionsScreen options_scr_;
  world::Options options_;
  void open_ready_menu();   // SELECT
  void after_ready_menu();
  bool ready_open_ = false, select_alone_ = false;
  bool menu_open_ = false, options_open_ = false, wants_exit_ = false, wants_update_ = false;
  audio::AudioPack audio_pack_;
  audio::Backend3ds audio_backend_;
  audio::Director audio_;
  int music_map_ = -1;
  bool music_dark_ = false;
  int applied_music_volume_ = -1, applied_se_volume_ = -1;
  int64_t last_save_seconds_ = -1;  // play_seconds at the last save or load; -1 = never
  bool sel_for_world_ = false;
  screens::DockPanel dock_;
  Phase phase_ = Phase::Title;
  bool dock_focus_ = false;
  bool keyboard_for_world_ = false;
  bool mart_for_world_ = false;
  bool game_for_world_ = false;
  bool pc_for_world_ = false;
  bool swallow_input_ = false;  // a screen opened this frame from the world
  bool has_save_ = false;
  world::SaveSpot loaded_spot_;
  int minute_ = 0;
  uint32_t frames_ = 0;
  char map_name_[96] = "";
  const char* place_line(char* buf, size_t size) const;
  battle::Trainer foe_trainer_, foe_trainer2_, partner_;
  mon::TrainerData trainers_, remix_trainers_, expert_trainers_;
  GamePeer peer_;
  world::BattleRequest battle_req_;
  int drawn_style_ = 0;      // the UI style of the last frame
  bool in_battle_ = false;   // a battle (or its evolutions) is under way
  int evo_next_ = 0;         // next party slot to check for evolution
  world::TerrainTable terrain_;
  world::GameState state_;
  world::ScriptData scripts_;
  world::World world_;
  MessageBox msg_box_;
  world::CharAtlas player_atlas_;
  gfx::CharTexture player_tex_;
  gfx::TilemapRenderer tiles_[world::World::kMaxSlots];
  gfx::CharTexture chars_[world::World::kMaxSlots];
  uint32_t gen_[world::World::kMaxSlots] = {};
  DrawItem items_[kMaxItems];

  int map_ids_[kMaxMaps] = {};
  int map_count_ = 0;
  int map_index_ = 0;
  int held_dir_ = 0;
  bool overlay_ = false;
  bool ok_ = false;

  C2D_TextBuf text_buf_ = nullptr;
  C2D_Text title_{}, info_{}, help_{}, coords_{}, status_text_{};
  char status_[128] = "";
  int last_x_ = -9999, last_y_ = -9999, last_map_ = -1;
  const char* last_status_ = nullptr;
  uint32_t last_status_frame_ = 0;
};

}  // namespace pif::app
