#include "app/overworld.h"

#include "app/updater.h"

#include <algorithm>
#include <3ds.h>

#include <cstdio>
#include <cstring>
#include <ctime>
#include <initializer_list>
#include <new>
#include <sys/stat.h>

#include "core/bytes.h"
#include "core/symbol.h"
#include "core/version.h"
#include "platform/file.h"
#include "world/text.h"

extern "C" const uint8_t pif_logo[];      // build/.../launch_logo.o (Makefile)
extern "C" const uint8_t pif_logo_end[];  // one past it; the same address when there is none

namespace pif::app {

namespace {
constexpr int kTopW = 400, kTopH = 240, kBotW = 320, kBotH = 240;
constexpr int T = world::kTilePx;
uint8_t g_save_buf[world::kSaveMaxBytes];  // for reading and writing any save
constexpr u32 kWhite = C2D_Color32(0xF0, 0xF0, 0xF0, 0xFF);
constexpr u32 kAccent = C2D_Color32(0xFF, 0xC8, 0x40, 0xFF);
constexpr u32 kHudBg = C2D_Color32(0x00, 0x00, 0x00, 0x90);
constexpr u32 kBlocked = C2D_Color32(0xFF, 0x30, 0x30, 0x60);
constexpr u32 kDot = C2D_Color32(0xFF, 0x40, 0x80, 0xFF);
constexpr u32 kBottomBg = C2D_Color32(0x10, 0x12, 0x1A, 0xFF);

// Where a new game puts the player for now: Pallet Town, outside the player's
// house. The real start is the intro (map 295: character creation, starter
// randomizer setup), which needs the Pokémon data of milestone 5.
constexpr int kStartMap = 42, kStartX = 12, kStartY = 10;

void parse(C2D_TextBuf b, C2D_Text* t, const char* s) {
  C2D_TextParse(t, b, s);
  C2D_TextOptimize(t);
}

int floor_div(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
}  // namespace

world::Blob SdPackSource::read_map(int map_id, Arena& arena) {
  char path[96];
  std::snprintf(path, sizeof path, "%s/map_%03d.pak", Overworld::pack_dir, map_id);
  const platform::FileData f = platform::read_pack_file(path, arena);
  return world::Blob{f.data, f.size};
}

size_t SdPackSource::map_bytes(int map_id) {
  char path[96];
  std::snprintf(path, sizeof path, "%s/map_%03d.pak", Overworld::pack_dir, map_id);
  return platform::map_slot_bytes(path);
}

bool SdPackSource::start_worker() {
  LightEvent_Init(&request_, RESET_ONESHOT);
  LightEvent_Init(&done_, RESET_ONESHOT);
  s32 prio = 0x30;
  svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
  // Below the main thread's priority; on the New 3DS try the extra core 2 first.
  thread_ = threadCreate(worker_main, this, 32 * 1024, prio + 1, 2, false);
  if (!thread_) thread_ = threadCreate(worker_main, this, 32 * 1024, prio + 1, -2, false);
  std::printf("pack loader thread: %s\n", thread_ ? "started" : "unavailable (loads block)");
  return thread_ != nullptr;
}

void SdPackSource::stop_worker() {
  if (!thread_) return;
  wait();
  quit_ = true;
  LightEvent_Signal(&request_);
  threadJoin(thread_, U64_MAX);
  threadFree(thread_);
  thread_ = nullptr;
}

void SdPackSource::worker_main(void* arg) {
  auto* self = static_cast<SdPackSource*>(arg);
  for (;;) {
    LightEvent_Wait(&self->request_);
    if (self->quit_) break;
    const world::Blob b = self->read_map(self->req_map_, *self->req_arena_);
    PackView v;
    self->result_ = b;
    self->result_ok_ = b && v.open(b.data, b.size, PackKind::Map) == PackError::None;
    __sync_synchronize();
    self->state_ = 2;
    LightEvent_Signal(&self->done_);
  }
}

void SdPackSource::begin_read(int map_id, Arena& arena) {
  if (!thread_) {
    PackSource::begin_read(map_id, arena);
    return;
  }
  wait();
  req_map_ = map_id;
  req_arena_ = &arena;
  LightEvent_Clear(&done_);
  state_ = 1;
  __sync_synchronize();
  LightEvent_Signal(&request_);
}

world::PackSource::Poll SdPackSource::poll(world::Blob* out, bool* crc_checked) {
  if (!thread_) return PackSource::poll(out, crc_checked);
  *crc_checked = false;
  if (state_ == 1) return Poll::Pending;
  if (state_ == 0) return Poll::Idle;
  __sync_synchronize();
  state_ = 0;
  if (!result_ok_) return Poll::Failed;
  *out = result_;
  *crc_checked = true;
  return Poll::Done;
}

void SdPackSource::wait() {
  while (thread_ && state_ == 1) LightEvent_Wait(&done_);
}

bool Overworld::init(void* world_mem, Arena& data_arena) {
  text_buf_ = C2D_TextBufNew(2048);
  pack_dir = kSdPackDir;
  map_count_ = platform::list_map_packs(kSdPackDir, map_ids_, kMaxMaps);
  if (map_count_ == 0) {
    map_count_ = platform::list_map_packs(kRomfsPackDir, map_ids_, kMaxMaps);
    if (map_count_ > 0) pack_dir = kRomfsPackDir;
  }
  std::printf("packs: %s (%d maps)\n", pack_dir, map_count_);
  if (map_count_ == 0) {
    std::snprintf(status_, sizeof status_, "No map_*.pak in %s", kSdPackDir);
    return false;
  }
  char path[96];
  std::snprintf(path, sizeof path, "%s/data.pak", pack_dir);
  const platform::FileData f = platform::read_file(path, data_arena);
  static PackView data;  // the player atlas points into it
  if (!f || data.open(f.data, f.size, PackKind::Data) != PackError::None) {
    std::snprintf(status_, sizeof status_, "data.pak missing or invalid (re-run the exporter)");
    return false;
  }
  const PackRecord terr = data.find(fourcc("TERR"));
  for (int i = 0; i < world::kTerrainSlots && terr && static_cast<uint32_t>(i * 4 + 4) <= terr.size; ++i)
    terrain_.flags[i] = rd32(terr.data + i * 4);
  if (!player_atlas_.load(data) || player_atlas_.sheet_count() < 4) {
    std::snprintf(status_, sizeof status_, "data.pak has no player sprites (re-run the exporter)");
    return false;
  }
  if (!player_tex_.load(player_atlas_)) {
    std::snprintf(status_, sizeof status_, "out of texture memory");
    return false;
  }
  if (!scripts_.load(data)) {
    std::snprintf(status_, sizeof status_, "data.pak event tables are invalid (re-run the exporter)");
    return false;
  }
  if (!mons_.load(data)) {
    std::snprintf(status_, sizeof status_, "data.pak has no Pokemon tables (re-run the exporter)");
    return false;
  }
  // mons.pak is optional: without it the summary shows no sprite.
  std::snprintf(path, sizeof path, "%s/mons.pak", pack_dir);
  const mon::SpritePack::Error se = sprite_pack_.open(path, data_arena);
  std::printf("mons.pak: %s (%d sprites)\n", se == mon::SpritePack::Error::None ? "ok" : "unavailable",
              sprite_pack_.count());
  // audio.pak is optional too: without it (or without the DSP firmware) the
  // game runs silent.
  std::snprintf(path, sizeof path, "%s/audio.pak", pack_dir);
  const audio::AudioPack::Error ae = audio_pack_.open(path, data_arena);
  const bool dsp = ae == audio::AudioPack::Error::None && audio_backend_.init(path);
  std::printf("audio.pak: %s (%d sounds)%s\n", ae == audio::AudioPack::Error::None ? "ok" : "unavailable",
              audio_pack_.count(), ae == audio::AudioPack::Error::None && !dsp ? ", no DSP (dspfirm.cdc missing?)" : "");
  if (dsp) {
    audio_.attach(&audio_pack_, &audio_backend_);
    ui::set_sound_hook(
        [](ui::UiSound s, void* self) {
          auto* o = static_cast<Overworld*>(self);
          o->audio_.play_default_se(s == ui::UiSound::Cursor ? audio::Default::CursorSe : audio::Default::DecisionSe);
        },
        this);
    ui::set_named_sound_hook(
        [](const char* name, bool jingle, void* self) {
          auto* o = static_cast<Overworld*>(self);
          if (jingle) o->audio_.play_me(audio::sound_key(audio::Cat::Me, name));
          else o->audio_.play_se(audio::sound_key(audio::Cat::Se, name));
        },
        this);
  }
  battlers_.init(&sprite_pack_, &mons_);
  painter_.init(&battlers_);
  sprite_facts_.pack = &sprite_pack_;
  world_.set_sprite_facts(&sprite_facts_);
  // ui.pak is optional: without it the Fusion Lab style uses the system font.
  std::snprintf(path, sizeof path, "%s/ui.pak", pack_dir);
  if (const platform::FileData uf = platform::read_file(path, data_arena))
    std::printf("ui.pak: %s\n", painter_.load_ui_pack(uf.data, uf.size) ? "ok" : "invalid");
  else
    std::printf("ui.pak: unavailable\n");
  source_.start_worker();
  msg_box_.init();
  msg_box_.set_painter(&painter_);
  load_options();
  update_clock();
  if (!world_.init(world_mem, kMemoryBytes, &source_, &terrain_, &state_, &scripts_, &mons_)) {
    std::snprintf(status_, sizeof status_, "world memory missing");
    return false;
  }
  world_.set_encounter_data(data.find(fourcc("ENCT")), data.find(fourcc("ENCM")));
  world_.set_home(kStartMap, kStartX, kStartY, world::kDown);
  town_map_.init(&scripts_.town_map(), &state_);
  bag_scr_.set_town_map(&town_map_);
  if (!trainers_.load(data.find(fourcc("TRNR")))) std::printf("data.pak: TRNR record invalid\n");
  if (!remix_trainers_.load(data.find(fourcc("TRNM")))) std::printf("data.pak: TRNM record invalid\n");
  if (!expert_trainers_.load(data.find(fourcc("TRNX")))) std::printf("data.pak: TRNX record invalid\n");
  peer_.init(&state_, &scripts_, mons_.nb_pokemon());
  screens::StorageScreen::Links links;
  links.summary = &summary_;
  links.fusion = &fusion_scr_;
  links.evolution = &evo_screen_;
  links.dex = &peer_;
  links.keyboard = &keyboard_;
  links.bag = &pc_bag_scr_;
  links.items = &scripts_;
  pc_scr_.connect(links);
  pc_menu_scr_.connect(&pc_scr_, &pc_bag_scr_, &party_scr_);
  bag_scr_.set_pc(&pc_scr_);
  bag_scr_.set_quest_log(&quest_scr_);
  hat_scr_.connect(&state_, &scripts_.wear());
  party_scr_.set_hats(&hat_scr_);
  summary_.set_hats(&hat_scr_);
  party_scr_.set_maps(&scripts_);
  summary_.set_maps(&scripts_);
  ok_ = true;
  // The launch screen's logo and the game's credits (D-061); both optional.
  game_art_ = data.find(fourcc("GART"));
  weather_.init(data.find(fourcc("WTHR")));
  pictures_.init(data.find(fourcc("PICT")));
  painter_.set_pictures(&pictures_);
  std::snprintf(path, sizeof path, "%s/wear.pak", pack_dir);
  std::printf("wear.pak: %s\n", looks_.init(path, &scripts_.wear(), data_arena) ? "ok" : "unavailable");
  painter_.set_looks(&looks_);
  battlers_.set_hats(&looks_);
  std::snprintf(path, sizeof path, "%s/dex.pak", pack_dir);
  std::printf("dex.pak: %s\n", dex_pack_.open(path) ? "ok" : "unavailable");
  battle_screen_.set_dex(&caught_page, this);
  session_.dex_pages = true;
  std::snprintf(path, sizeof path, "%s/battle.pak", pack_dir);
  std::printf("battle.pak: %s\n", battle_art_.open(path) ? "ok" : "unavailable");
  battle_screen_.set_art(&battle_art_);
  backdrops_.init(data.find(fourcc("PICT")));
  anims_.init(data.find(fourcc("PICT")), &world_.anim_data());
  // The logo linked into the app goes first: packs converted on a player's PC or
  // 3DS only hold the game's own.
  const bool own_logo = painter_.load_logo(pif_logo, static_cast<uint32_t>(pif_logo_end - pif_logo));
  const PackRecord logo = own_logo ? PackRecord{} : data.find(fourcc("LOGO"));
  std::printf("logo: %s\n", own_logo ? "app" : logo && painter_.load_logo(logo.data, logo.size) ? "pack" : "none");
  if (const PackRecord cred = data.find(fourcc("CRED"))) {
    credits_text_ = reinterpret_cast<const char*>(cred.data);
    credits_len_ = cred.size;
  }
  // Start-up: the launch screen, then Continue / New Game in a save slot.
  open_launch();
  refresh_text();
  return true;
}

void Overworld::reset_state() {
  // Placement new: GameState is too big for a temporary on the main stack.
  state_.~GameState();
  new (&state_) world::GameState();
  update_clock();
}

void Overworld::begin_play(int map_id, int x, int y, int dir) {
  audio_.stop_bgm();  // the title music; the map's own starts in pump_audio
  music_map_ = -1;
  // The intro map (295) marks a game as made by this version of the game. Some
  // events still have an older version's story behind these switches: without
  // 825, Silph Co. leads to its old top floor. Also for saves from before.
  for (int sw : {108, 668, 799, 800, 825, 909, 910, 971}) state_.set_switch(sw, true);
  int index = -1;
  for (int i = 0; i < map_count_; ++i)
    if (map_ids_[i] == map_id) index = i;
  if (index >= 0 && world_.start(map_id, x, y, dir)) {
    map_index_ = index;
  } else {
    start_on(0);
  }
  phase_ = Phase::Playing;
  sync_slots();
  refresh_text();
}

bool Overworld::save_game() {
  const world::Player& p = world_.player();
  return save_game_at(world_.current() ? world_.current()->map_id : kStartMap, p.x, p.y, p.dir);
}

bool Overworld::save_game_at(int map_id, int x, int y, int dir, bool quiet) {
  world::SaveSpot spot;
  spot.map_id = map_id;
  spot.x = x;
  spot.y = y;
  spot.dir = dir;
  std::snprintf(spot.map_name, sizeof spot.map_name, "%.47s", map_name_);
  mkdir("sdmc:/3ds", 0777);
  mkdir(kSaveDir, 0777);
  char path[96];
  const bool ok = world::save_slot_path(kSaveDir, slot_, path, sizeof path) &&
                  world::write_save_file(path, state_, spot, g_save_buf, sizeof g_save_buf);
  std::printf("save: slot %d %s\n", slot_ + 1, ok ? "written" : "FAILED");
  if (ok) {
    has_save_ = true;
    last_save_seconds_ = state_.play_seconds;
    if (!quiet) audio_.play_default_se(audio::Default::SaveSe);
    state_.steps_since_save = 0;
    slots_[slot_].fill(state_, map_name_);
    if (options_.last_slot != slot_) {
      options_.last_slot = static_cast<uint8_t>(slot_);
      store_options();
    }
  }
  return ok;
}

// Autosave (D-121): what set it off may be an event, a battle or a step; the
// save waits until the player could have opened the menu to save by hand.
void Overworld::autosave() {
  if (!state_.autosave_due || !dock_enabled() || world_.transferring() || world_.battle_pending()) return;
  const world::Player& p = world_.player();
  if (p.jumping || p.route.forcing || !world_.current()) return;
  state_.autosave_due = false;
  autosaved_ = save_game_at(world_.current()->map_id, p.x, p.y, p.dir, true);
  if (!autosaved_) state_.steps_since_save = 0;  // not at every step from here on
  autosave_note_ = 90;
}

// Reads every slot's save for the cards; leaves state_ reset.
void Overworld::scan_slots() {
  for (int i = 0; i < world::kSaveSlots; ++i) {
    screens::SlotInfo& info = slots_[i];
    info = screens::SlotInfo();
    char path[96];
    if (!world::save_slot_path(kSaveDir, i, path, sizeof path)) continue;
    world::SaveSpot spot;
    int which = 0;
    const world::SaveError e = world::load_save_file(path, g_save_buf, sizeof g_save_buf, &state_, &spot, &which);
    if (e == world::SaveError::None) {
      info.fill(state_, spot.map_name);
      info.from_backup = which == 2;
    } else if (e != world::SaveError::Short) {
      info.state = screens::SlotInfo::State::Damaged;
      std::snprintf(info.problem, sizeof info.problem, "%s", world::save_error_text(e));
    }
    std::printf("save slot %d: %s\n", i + 1,
                info.state == screens::SlotInfo::State::Ok ? "found" : world::save_error_text(e));
  }
  reset_state();
}

void Overworld::open_launch() {
  scan_slots();
  screens::LaunchScreen::Setup s;
  s.slots = slots_;
  s.last_slot = options_.last_slot;
  s.host = this;
  s.options = &options_;
  options_scr_.set_update_host(this);
  s.options_screen = &options_scr_;
  s.slot_screen = &slot_scr_;
  s.credits_screen = &credits_scr_;
  s.credits = credits_text_;
  s.credits_len = credits_len_;
  s.sprites = &battlers_;
  s.max_species = mons_.nb_pokemon();
  s.seed = static_cast<uint32_t>(svcGetSystemTick());
  static char version[48];
  std::snprintf(version, sizeof version, "%s v%s", kAppName, kVersion);
  s.version = version;
  launch_.open(s);
  phase_ = Phase::Title;
  painter_.clear_text();
  stack_.push(&launch_, ui_);
}

void Overworld::launch_music(Music m) {
  uint32_t key = audio_pack_.default_key(m == Music::Credits ? audio::Default::CreditsBgm : audio::Default::TitleBgm);
  // Packs from converter versions before 35 lack IF 6.9.5's title track: Pallet Town's music instead of silence.
  audio::Sound s;
  audio::MapMusic town;
  if (!audio_pack_.find(key, &s) && audio_pack_.map_music(kStartMap, &town)) key = town.key;
  audio_.fade_bgs(0);
  audio_.play_bgm(key);
}

const char* Overworld::update_label() {
  if (updater::state() != updater::State::Available) return nullptr;
  static char label[64];
  std::snprintf(label, sizeof label, "Version %s is out: tap to update", updater::available().version.str().c_str());
  return label;
}

void Overworld::check_updates() { updater::start_check(); }
const char* Overworld::update_status() { return updater::status_text(); }

bool Overworld::delete_slot(int slot) {
  char path[96];
  if (!world::save_slot_path(kSaveDir, slot, path, sizeof path)) return false;
  const bool ok = world::delete_save_file(path);
  std::printf("save slot %d: %s\n", slot + 1, ok ? "deleted" : "delete FAILED");
  return ok;
}

void Overworld::options_closed(bool changed) {
  msg_box_.set_reveal_per_frame(options_.reveal_per_frame());
  if (changed) store_options();
}

// Called once when the bottom-screen stack empties.
void Overworld::after_screens() {
  if (menu_open_ || options_open_) {
    after_start_menu();
    return;
  }
  if (ready_open_) {
    after_ready_menu();
    return;
  }
  if (phase_ == Phase::Title) {
    using C = screens::LaunchScreen::Choice;
    slot_ = launch_.slot();
    if (launch_.choice() == C::Update) {
      wants_update_ = true;
      wants_exit_ = true;
      return;
    }
    if (launch_.choice() == C::Continue) {
      char path[96];
      int which = 0;
      const bool ok = world::save_slot_path(kSaveDir, slot_, path, sizeof path) &&
                      world::load_save_file(path, g_save_buf, sizeof g_save_buf, &state_, &loaded_spot_, &which) ==
                          world::SaveError::None;
      if (!ok) {  // the file changed since the scan: back to the launch screen
        open_launch();
        return;
      }
      has_save_ = true;
      state_.register_kept_pokemon(mons_.nb_pokemon());
      state_.seed_learned_moves(mons_);
      if (state_.variable(99) == 0) {  // saves from before the house stairs fix
        state_.set_variable(99, 10);
        state_.set_variable(52, state_.player_character == 1 ? 0 : 1);
      }
      last_save_seconds_ = state_.play_seconds;
      if (options_.last_slot != slot_) {
        options_.last_slot = static_cast<uint8_t>(slot_);
        store_options();
      }
      begin_play(loaded_spot_.map_id, loaded_spot_.x, loaded_spot_.y, loaded_spot_.dir);
      return;
    }
    const bool plus = launch_.choice() == C::NewGamePlus;
    bool saves = false, won = false;
    for (const screens::SlotInfo& s : slots_) {
      saves |= s.state == screens::SlotInfo::State::Ok;
      won |= s.state == screens::SlotInfo::State::Ok && s.new_game_plus;
    }
    // A damaged save in this slot is replaced at the first save.
    has_save_ = slots_[slot_].state != screens::SlotInfo::State::Empty;
    last_save_seconds_ = -1;
    // New Game: the intro map is not exported yet (D-047); ask the name here.
    carried_ = false;
    if (plus) {
      char path[96];
      int which = 0;
      carried_ = world::save_slot_path(kSaveDir, launch_.plus_slot(), path, sizeof path) &&
                 world::load_save_file(path, g_save_buf, sizeof g_save_buf, &state_, &loaded_spot_, &which) ==
                     world::SaveError::None &&
                 world::start_new_game_plus(&state_);
      if (!carried_) {
        std::printf("new game+: slot %d could not be read\n", launch_.plus_slot() + 1);
        reset_state();
        open_launch();
        return;
      }
      update_clock();
    } else {
      reset_state();
    }
    state_.new_game_plus = won;
    state_.mon_rng.state = static_cast<uint32_t>(svcGetSystemTick()) | 1u;
    state_.trainer_id = state_.mon_rng.next();
    state_.modes.reseed(state_.mon_rng.next());
    state_.set_switch(world::kSwNewGamePlus, saves);
    character_.open(&state_, saves, won);
    phase_ = Phase::Naming;
    painter_.clear_text();
    stack_.push(&character_, ui_);
    return;
  }
  if (phase_ == Phase::Naming) {
    if (character_.cancelled()) {
      open_launch();
      return;
    }
    std::snprintf(state_.player_name, sizeof state_.player_name, "%.*s", int(sizeof state_.player_name) - 1,
                  character_.name());
    state_.player_character = character_.female() ? 1 : 0;
    // What the intro map (295) sets before Pallet: age (variable 99, its
    // default 10) and gender (variable 52, 1 = boy). The stairs in the
    // player's house (common event 101) pick the bedroom map from them.
    state_.set_variable(99, 10);
    state_.set_variable(52, state_.player_character == 1 ? 0 : 1);
    // setupStartingOutfit: in pajamas, owning the gender's outfit. The mother
    // sends the player back upstairs to change at the wardrobe.
    state_.start_outfit();
    state_.skin = static_cast<uint8_t>(character_.skin());
    state_.hair_version = static_cast<uint8_t>(character_.hair());
    state_.running_shoes = true;
    state_.set_difficulty(character_.difficulty());
    state_.lowest_difficulty = static_cast<uint8_t>(character_.difficulty());
    if (carried_) world::settle_carried_pokemon(state_, mons_);
    if (character_.mode() == world::GameMode::Legendary) world::add_legendary_eggs(state_, mons_);
    // The intro's last event (map 186) wakes the player in their bedroom,
    // the map common event 101 would pick: 69 for a boy aged 10, 68 for a girl.
    begin_play(state_.player_character == 1 ? 68 : 69, 8, 9, world::kUp);
    return;
  }
  if (keyboard_for_world_) {
    keyboard_for_world_ = false;
    world_.finish_text(keyboard_.text());
  }
  if (mart_for_world_) {
    mart_for_world_ = false;
    world_.finish_mart();
  }
  if (game_for_world_) {
    game_for_world_ = false;
    if (cards_for_world_ && card_scr_.bought()) world_.accept_game();
    if (wear_for_world_ && wear_scr_.dyed()) world_.accept_game();
    cards_for_world_ = wear_for_world_ = false;
    painter_.unload_art();
    world_.finish_game();
  }
  if (pc_for_world_) {
    pc_for_world_ = false;
    world_.finish_pc();
  }
  if (sel_for_world_) {
    sel_for_world_ = false;
    world_.finish_selection(sel_scr_.slots(), sel_scr_.count());
  }
  if (state_.field_item) {
    world_.use_field_item(state_.field_item);
    state_.field_item = 0;
  }
  if (state_.field_move.move) world_.use_field_move();
  refresh_text();
}

bool Overworld::dock_enabled() const {
  return phase_ == Phase::Playing && !in_battle_ && !world_.event_running() && !world_.message().active &&
         world_.fishing_dots() < 0 && !state_.menu_disabled;
}

void Overworld::open_party() {
  if (state_.party.count == 0) return;
  party_scr_.set_state(&state_, &town_map_);
  party_scr_.open(&mons_, &state_.party, &battlers_, &summary_, state_.player_name, state_.trainer_id);
  painter_.clear_text();
  stack_.push(&party_scr_, ui_);
  dock_focus_ = false;
}

// pbUseKeyItem.
void Overworld::open_ready_menu() {
  party_scr_.set_state(&state_, &town_map_);
  party_scr_.open(&mons_, &state_.party, &battlers_, &summary_, state_.player_name, state_.trainer_id);
  if (!ready_scr_.open(&state_, &scripts_, &mons_, &party_scr_)) {
    world_.notice("An item in the Bag can be registered to SELECT for instant use.");
    return;
  }
  ready_open_ = true;
  dock_focus_ = false;
  painter_.clear_text();
  stack_.push(&ready_scr_, ui_);
}

void Overworld::after_ready_menu() {
  ready_open_ = false;
  const uint32_t what = ready_scr_.picked();
  painter_.clear_text();
  if (!what) {
    refresh_text();
  } else if (ready_scr_.slot() >= 0) {
    party_scr_.use_field_move(ready_scr_.slot(), what);
    stack_.push(&party_scr_, ui_);
  } else {
    bag_scr_.open(&state_, &scripts_, &mons_, &party_scr_, &battlers_, &fusion_scr_, &evo_screen_, &peer_);
    bag_scr_.use_item(what);
    stack_.push(&bag_scr_, ui_);
  }
}

void Overworld::shutdown() {
  ui::set_sound_hook(nullptr, nullptr);
  audio_backend_.shutdown();
  source_.stop_worker();
  for (int i = 0; i < world::World::kMaxSlots; ++i) {
    tiles_[i].unload();
    chars_[i].unload();
  }
  player_tex_.unload();
  tint_.shutdown();
  msg_box_.shutdown();
  painter_.shutdown();
  battlers_.shutdown();
  sprite_pack_.close();
}

void Overworld::update_clock() {
  // The game reads the real-time clock for day/night switches and berry timers.
  // Hotels and the Sleeping Bag move it on (UnrealTime::EXTRA_SECONDS).
  const time_t now = time(nullptr) + state_.variable(79);
  const struct tm* t = gmtime(&now);  // the 3DS RTC is local time; libctru reports it as UTC
  state_.unix_time = static_cast<int64_t>(now);
  state_.days = static_cast<int32_t>(now / 86400);
  if (t) {
    state_.hour = t->tm_hour;
    minute_ = t->tm_min;
    state_.minute = t->tm_min;
    state_.day_of_month = t->tm_mday;
    state_.year = t->tm_year + 1900;
  }
}

void Overworld::start_on(int index) {
  map_index_ = (index % map_count_ + map_count_) % map_count_;
  const int id = map_ids_[map_index_];
  if (!world_.start(id, 0, 0, world::kDown)) return;
  const world::MapData& m = world_.current()->map;
  // Nearest tile to the centre that can be left in some direction.
  const int cx = m.width() / 2, cy = m.height() / 2;
  const int dirs[4] = {world::kDown, world::kLeft, world::kRight, world::kUp};
  for (int r = 0; r < m.width() + m.height(); ++r)
    for (int y = cy - r; y <= cy + r; ++y)
      for (int x = cx - r; x <= cx + r; ++x) {
        if (!m.valid(x, y)) continue;
        for (int d : dirs)
          if (world_.player_can_pass(x, y, d)) {
            world_.start(id, x, y, world::kDown);
            return;
          }
      }
}

int Overworld::read_dir(uint32_t down, uint32_t held) {
  // Latest pressed direction wins, like mkxp-z's Input.dir4.
  static const uint32_t keys[4] = {KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_UP};
  static const int dirs[4] = {world::kDown, world::kLeft, world::kRight, world::kUp};
  for (int i = 0; i < 4; ++i)
    if (down & keys[i]) held_dir_ = dirs[i];
  for (int i = 0; i < 4; ++i)
    if (held_dir_ == dirs[i] && !(held & keys[i])) held_dir_ = 0;
  if (held_dir_ == 0)
    for (int i = 0; i < 4; ++i)
      if (held & keys[i]) held_dir_ = dirs[i];
  return held_dir_;
}

static_assert(ui::keys::A == KEY_A && ui::keys::B == KEY_B && ui::keys::X == KEY_X && ui::keys::Y == KEY_Y &&
                  ui::keys::L == KEY_L && ui::keys::R == KEY_R && ui::keys::DUp == KEY_DUP &&
                  ui::keys::DDown == KEY_DDOWN && ui::keys::DLeft == KEY_DLEFT && ui::keys::DRight == KEY_DRIGHT &&
                  ui::keys::Select == KEY_SELECT && ui::keys::Touch == KEY_TOUCH && ui::keys::CUp == KEY_CPAD_UP,
              "ui::keys must match libctru");

void Overworld::update_ui(uint32_t down, uint32_t held) {
  touchPosition tp{};
  const bool touching = (held & KEY_TOUCH) != 0;
  if (touching) hidTouchRead(&tp);
  frame_.down = down;
  frame_.held = held;
  frame_.act = ui::act_from_keys(down);
  frame_.touch = touch_.feed(touching, tp.px, tp.py);
}

// Debug (SELECT held + Y): a random level 5-50 Pokémon, a fusion half the time.
void Overworld::debug_add_pokemon() {
  if (state_.party.count >= mon::kPartySize) return;
  const int n = mons_.species_count();
  mon::BaseSpecies a, b;
  if (!mons_.species_at(state_.mon_rng.below(n), &a) || !mons_.species_at(state_.mon_rng.below(n), &b)) return;
  const uint32_t id = (state_.mon_rng.next() & 1) ? a.id : static_cast<uint32_t>(a.id) * mons_.nb_pokemon() + b.id;
  mon::Pokemon p;
  if (mon::create_pokemon(mons_, id, 5 + state_.mon_rng.below(46), state_.trainer_id, state_.mon_rng, &p))
    state_.party.add(p);
  state_.add_item(symbol_hash("POKEBALL"), 5);  // and something to catch with
  state_.add_item(symbol_hash("POTION"), 2);    // and to heal with
  if (!state_.item_quantity(symbol_hash("DNASPLICERS"))) state_.add_item(symbol_hash("DNASPLICERS"), 1);  // and to fuse
  refresh_text();
}

// Settings::*_PLACEHOLDER_* variables hold a species: a symbol (hashed by the
// script compiler), an id_number or a fusion id.
uint32_t Overworld::placeholder_species(void* self, int variable) {
  auto* o = static_cast<Overworld*>(self);
  const int32_t v = o->state_.variable(variable);
  if (v == 0) return 0;
  if (const uint16_t id = o->mons_.species_by_hash(static_cast<uint32_t>(v))) return mon::base_id(id);
  const int nb = o->mons_.nb_pokemon();
  return v > 0 && v <= nb * nb + nb ? static_cast<uint32_t>(v) : 0;
}

namespace {
// GameData::Weather's category, as pbPrepareBattle sets it.
battle::Weather battle_weather(world::Weather w) {
  switch (w) {
    case world::Weather::Rain:
    case world::Weather::Storm:
    case world::Weather::HeavyRain: return battle::Weather::Rain;
    case world::Weather::Snow:
    case world::Weather::Blizzard: return battle::Weather::Hail;
    case world::Weather::Sandstorm: return battle::Weather::Sandstorm;
    case world::Weather::Sunny: return battle::Weather::Sun;
    case world::Weather::Wind:
    case world::Weather::StrongWinds: return battle::Weather::StrongWinds;
    default: return battle::Weather::None;
  }
}
}  // namespace

// One of the wild Pokémon of a battle (pbGenerateWildPokemon): owned by the
// player from the start (Pokemon.new).
bool Overworld::make_wild(uint32_t species, int level, mon::Pokemon* out) {
  if (!mon::create_pokemon(mons_, species, level, state_.trainer_id, state_.mon_rng, out)) return false;
  const mon::Pokemon* lead = state_.party.first() >= 0 ? &state_.party.mons[state_.party.first()] : nullptr;
  mon::give_wild_item(mons_, lead && mons_.ability_hash(lead->ability) == symbol_hash("COMPOUNDEYES"), state_.mon_rng, out);
  if (world_.hidden_ability_map()) mon::random_ability(mons_, out, state_.mon_rng);
  state_.stamp_obtained(out, state_.map_id);
  return true;
}

// Settings::RIVAL_NAMES: the rival's name is in variable 12 once chosen.
void Overworld::name_trainer(battle::Trainer* out, uint32_t type, const char* name, const char* type_name) const {
  if (type == symbol_hash("RIVAL1") || type == symbol_hash("RIVAL2") || type == symbol_hash("CHAMPION"))
    if (const char* v = state_.variable_str(12)) name = v;
  std::snprintf(out->name, sizeof out->name, "%s", name);
  std::snprintf(out->type_name, sizeof out->type_name, "%s", type_name);
  if (state_.difficulty() == world::GameState::kHard) out->skill = 100;  // Trainer#skill_level
  std::snprintf(out->full_name, sizeof out->full_name, "%s %s", type_name, name);
}

void Overworld::equip_trainer(const mon::TrainerInfo& t, const char* end_speech, battle::Trainer* out) {
  char speech[battle::kMsgBytes];
  world::expand_message(end_speech[0] ? end_speech : t.lose_text, speech, sizeof speech, state_);
  std::snprintf(out->lose_text, sizeof out->lose_text, "%s", speech);
  out->skill = std::max(out->skill, t.skill);  // 100 on hard
  out->base_money = t.base_money;
  out->item_count = std::min(t.item_count, battle::kMaxFoeItems);
  for (int i = 0; i < out->item_count; ++i) out->items[i] = t.item(i);
}

// getTrainersDataMode: Remix and Expert Mode have their own tables. Those lack
// a few trainers, who then keep their usual team.
bool Overworld::find_trainer(uint32_t type, const char* name, int version, mon::TrainerInfo* out) const {
  const mon::TrainerData* own = state_.switch_on(world::kSwRemix)    ? &remix_trainers_
                                : state_.switch_on(world::kSwExpert) ? &expert_trainers_
                                                                     : nullptr;
  return (own && own->find(type, name, version, out)) || trainers_.find(type, name, version, out);
}

// GameData::Trainer#to_trainer, the randomizer's part included.
int Overworld::make_team(const mon::TrainerInfo& t, int force_level, mon::Pokemon* out) {
  struct Ctx {
    Overworld* self;
    const mon::TrainerInfo* t;
    uint32_t salt;  // another one each battle, for gyms that change
  } ctx{this, &t, state_.mon_rng.next()};
  const int n = mon::build_trainer_party(
      mons_, t,
      [](void* c, int variable) {
        auto* x = static_cast<Ctx*>(c);
        return x->self->world_.randomizer().reversed(placeholder_species(x->self, variable));
      },
      &ctx, state_.mon_rng.next(), state_.mon_rng, out, force_level, state_.difficulty() == world::GameState::kHard,
      [](void* c, uint32_t species, int index) {
        auto* x = static_cast<Ctx*>(c);
        const world::Randomizer& r = x->self->world_.randomizer();
        return r.reversed(r.trainer(x->t->type_hash, x->t->name, x->t->version, index, species, x->salt));
      });
  if (state_.switch_on(world::kSwHeldItems))
    for (int i = 0; i < n; ++i) out[i].item = world_.randomizer().held_item(state_.mon_rng);
  return n;
}

// The partner's side: an NPCTrainer of that name and type, without items. The
// party is made once, for their first battle.
bool Overworld::ready_partner(battle::Trainer* out) {
  world::GameState::Partner& p = state_.partner;
  if (!p.type) return false;
  mon::TrainerInfo t;
  if (!find_trainer(p.type, p.name, p.version, &t)) {
    world_.set_status("partner %s (version %d) is not in data.pak", p.name, p.version);
    return false;
  }
  if (p.party.count == 0)
    p.party.count = make_team(t, 0, p.party.mons);
  if (p.party.able_count() == 0) return false;
  *out = battle::Trainer{};
  name_trainer(out, p.type, t.name, t.type_name);
  out->skill = std::max(out->skill, t.skill);
  return true;
}

bool Overworld::start_battle(const world::BattleRequest& request) {
  static mon::Pokemon foe[mon::kPartySize], foe2[mon::kPartySize];
  world::BattleRequest r = request;
  int n = 0, n2 = 0;
  battle::BattleSetup s;
  const bool hard = state_.difficulty() == world::GameState::kHard;
  if (r.kind == world::BattleRequest::Kind::Wild) {
    if (make_wild(r.species, r.level, &foe[0])) {
      n = 1;
      if (r.shiny) foe[0].shiny = 1;
      if (r.roamer >= 0) world_.start_roamer_battle(r.roamer, foe[0], &foe[0]);
    }
    for (int i = 0; i < 2 && n > 0; ++i)
      if (r.more[i] && make_wild(r.more[i], r.more_level[i], &foe[n])) ++n;
    for (int i = 0; i < n; ++i) {  // setPokemonMoves, and an ability of their own
      for (int m = 0; i < 2 && r.rules.moves[i][0] && m < mon::kMaxMoves; ++m) {
        mon::MoveInfo mi;
        foe[i].moves[m] = r.rules.moves[i][m] ? mons_.move_by_hash(r.rules.moves[i][m]) : mon::kNone16;
        foe[i].pp_ups[m] = 0;
        foe[i].pp[m] = foe[i].moves[m] != mon::kNone16 && mons_.move(foe[i].moves[m], &mi) ? static_cast<uint8_t>(mi.pp) : 0;
      }
      if (r.rules.ability) foe[i].ability = mons_.ability_by_hash(r.rules.ability);
    }
  } else {
    mon::TrainerInfo t;
    world::ScriptData::ClassInfo cls;
    if (!r.frontier && !r.team && find_trainer(r.trainer_type, r.trainer_name, r.version, &t)) {
      // One of the game's own trainers.
    } else if ((r.custom_count > 0 || r.frontier || r.team) && scripts_.trainer_class(r.trainer_type, &cls)) {
      // A team of its own under any name: only the class matters.
      t.name = r.trainer_name;
      t.type_name = cls.name;
      t.lose_text = "...";
      t.skill = cls.skill;
      t.base_money = cls.base_money;
    } else {
      world_.set_status("trainer %s (version %d) is not in data.pak", r.trainer_name, r.version);
      return false;
    }
    if (r.frontier) {
      for (int i = 0; i < state_.frontier.foe.count; ++i) foe[n++] = state_.frontier.foe.mons[i];
    } else if (r.team) {
      for (int i = 0; i < world_.foe_team().count; ++i) foe[n++] = world_.foe_team().mons[i];
    } else if (r.custom_count > 0) {  // customTrainerBattle: plain Pokémon of these species
      const uint32_t owner = state_.mon_rng.next();
      for (int i = 0; i < r.custom_count; ++i)
        if (mon::create_pokemon(mons_, r.custom[i], r.force_level, owner, state_.mon_rng, &foe[n])) ++n;
    } else {
      n = make_team(t, r.force_level, foe);
    }
    foe_trainer_ = battle::Trainer{};
    name_trainer(&foe_trainer_, r.trainer_type, t.name, t.type_name);
    equip_trainer(t, r.end_speech, &foe_trainer_);
    if (r.team) {  // League rematches: 2, 4 or 6 Full Restores
      foe_trainer_.item_count = r.full_restores;
      for (int i = 0; i < r.full_restores; ++i) foe_trainer_.items[i] = symbol_hash("FULLRESTORE");
    }
    s.trainer = &foe_trainer_;
    if (r.second_type) {
      if (!find_trainer(r.second_type, r.second_name, r.second_version, &t)) {
        world_.set_status("trainer %s (version %d) is not in data.pak", r.second_name, r.second_version);
        return false;
      }
      n2 = make_team(t, 0, foe2);
      foe_trainer2_ = battle::Trainer{};
      name_trainer(&foe_trainer2_, r.second_type, t.name, t.type_name);
      equip_trainer(t, r.second_speech, &foe_trainer2_);
      if (n2 > 0) {
        s.trainer2 = &foe_trainer2_;
        s.foe2 = foe2;
        s.foe2_count = n2;
      }
    }
  }
  if (n == 0) {
    world_.set_status("battle: no Pok\xC3\xA9mon in scope for this opponent");
    return false;
  }
  s.data = &mons_;
  s.peer = &peer_;
  s.party = state_.party.mons;
  s.party_count = state_.party.count;
  s.player_name = state_.player_name;
  s.player_id = state_.trainer_id;
  s.money = &state_.money;
  s.badge_count = state_.badge_count();
  const world::GameState::Challenge& c = state_.challenge;
  s.easy = state_.difficulty() == world::GameState::kEasy;
  s.hard = hard;
  s.switch_style = !c.set_style;
  s.level_caps = c.level_caps;
  s.no_reviving = c.no_reviving;
  s.no_healing = c.no_heals_battle;
  s.map_id = world_.current() ? world_.current()->map_id : 0;
  s.time_of_day = state_.hour >= 20 || state_.hour < 6 ? 2 : (state_.hour >= 17 ? 1 : 0);
  s.seed = state_.mon_rng.next() ^ static_cast<uint32_t>(svcGetSystemTick());
  s.can_lose = r.can_lose;
  s.can_run = r.can_run;
  s.no_balls = r.no_balls;
  s.internal = !r.frontier;
  s.foe_flees = r.roamer >= 0;
  if (!r.frontier) s.weather = battle_weather(state_.weather);
  const bool safari = s.trainer == nullptr && world_.in_safari();
  if (safari) s.safari_balls = state_.safari_balls;
  s.foe = foe;
  s.foe_count = n;
  r.settle(ready_partner(&partner_), n + n2);
  s.mine_size = r.rules.mine;
  s.foe_size = r.rules.foes;
  s.money_gain = !r.rules.no_money;
  s.exp_gain = !r.rules.no_exp;
  if (r.with_partner) {
    s.partner = &partner_;
    s.partner_party = state_.partner.party.mons;
    s.partner_count = state_.partner.party.count;
  }
  session_.animations = options_.battle_effects != 0;
  if (!session_.begin(s)) {
    world_.set_status("battle: could not start the battle thread");
    return false;
  }
  battle_req_ = r;
  battle_req_.safari = safari;
  in_battle_ = true;
  evo_next_ = 0;
  start_battle_music(r);
  battle_art_.enter(s.map_id, state_.surfing, world_.standing_on(), s.time_of_day);
  battle_screen_.open(&session_, &mons_, &battlers_, &peer_);
  painter_.clear_text();
  stack_.push(&battle_screen_, ui_);
  return true;
}

void Overworld::hatch_sound(screens::HatchScreen::Sound s, void* user) {
  using S = screens::HatchScreen::Sound;
  auto* o = static_cast<Overworld*>(user);
  switch (s) {
    case S::Start:
      o->audio_.memorize();
      o->audio_.play_bgm(o->audio_pack_.default_key(audio::Default::EvolutionBgm));
      break;
    case S::Shake: o->audio_.play_se(audio::sound_key(audio::Cat::Se, "Battle ball shake")); break;
    case S::Break: o->audio_.play_se(audio::sound_key(audio::Cat::Se, "Battle recall")); break;
    case S::Cry:
      o->audio_.play_cry(static_cast<int>(o->hatch_scr_.pokemon()->species_id(o->mons_.nb_pokemon())));
      break;
    case S::Fanfare:
      o->audio_.restore();
      o->audio_.play_default_me(audio::Default::EvolutionMe);
      break;
  }
}

void Overworld::trade_sound(screens::TradeScreen::Sound s, void* user) {
  using S = screens::TradeScreen::Sound;
  auto* o = static_cast<Overworld*>(user);
  const auto cry = [o](const mon::Pokemon* p) { o->audio_.play_cry(static_cast<int>(p->species_id(o->mons_.nb_pokemon()))); };
  const auto se = [o](const char* name) { o->audio_.play_se(audio::sound_key(audio::Cat::Se, name), 100); };
  switch (s) {
    case S::Start:
      o->audio_.memorize();
      o->audio_.stop_bgm();
      cry(o->trade_scr_.sent());
      break;
    case S::Recall: se("Battle recall"); break;
    case S::Absorb: se("Battle jump to ball"); break;
    case S::Drop: se("Battle ball drop"); break;
    case S::Cry: cry(o->trade_scr_.got()); break;
    case S::End: o->audio_.restore(); break;
  }
}

// After the battle screen closes: pbEvolutionCheck for party members that
// levelled up (not after a loss or draw: MECHANICS_GENERATION 5), one
// evolution screen at a time, then the result goes back to the world.
void Overworld::after_battle() {
  battle_art_.leave();
  const int decision = session_.decision();
  const bool lost = decision == 2 || decision == 5;
  while (!lost && evo_next_ < state_.party.count) {
    const int i = evo_next_++;
    mon::Pokemon& p = state_.party.mons[i];
    const int start = session_.start_level(i);
    if (start && p.level == start) continue;
    const mon::EvolutionCheck c = mon::check_evolution_on_level_up(mons_, p, state_.day());
    if (!c.target && !c.both_halves) continue;
    if (evo_screen_.open(&mons_, &p, c, &battlers_, &peer_)) {
      painter_.clear_text();
      stack_.push(&evo_screen_, ui_);
      return;
    }
  }
  in_battle_ = false;
  audio_.battle_end();
  if (battle_req_.safari) state_.safari_balls = session_.battle().safari_balls;
  if (battle_req_.roamer >= 0) world_.end_roamer_battle(battle_req_.roamer, decision, session_.foe(0));
  world_.finish_battle(battle_req_, decision);
  refresh_text();
}

void Overworld::update(uint32_t down, uint32_t held) {
  if (!ok_) return;
  update_ui(down, held);
  pump_audio();
  if (phase_ == Phase::Playing && ++frames_ % 60 == 0 && state_.play_seconds < 0xFFFFFFF0u) ++state_.play_seconds;
  static bool had_screens = false;
  if (!stack_.empty()) {
    had_screens = true;
    update_clock();
    return;  // the screen runs in draw_bottom, where its widgets draw; the world waits
  }
  if (had_screens) {
    had_screens = false;
    after_screens();
    if (!stack_.empty()) return;
  }
  if (phase_ != Phase::Playing) return;
  if (in_battle_) {
    after_battle();
    if (in_battle_) return;
  }
  if ((down & KEY_Y) && !world_.event_running() && !world_.message().active) {
    if ((held & KEY_SELECT) && options_.show_perf) {
      debug_add_pokemon();
    } else if (dock_enabled() && state_.party.count > 0) {
      open_party();
      return;
    }
  }
  // START: the menu (D-057), when the player could open the dock.
  if ((down & KEY_START) && dock_enabled()) {
    open_start_menu();
    return;
  }
  // SELECT: the ready menu. With the debug tools on it is also held for their
  // shortcuts, so it counts when it is let go without another button.
  if (down & KEY_SELECT) select_alone_ = true;
  if ((held & KEY_SELECT) && ((down | held) & ~static_cast<uint32_t>(KEY_SELECT))) select_alone_ = false;
  if (select_alone_ && (options_.show_perf ? !(held & KEY_SELECT) : (down & KEY_SELECT) != 0)) {
    select_alone_ = false;
    if (dock_enabled()) {
      open_ready_menu();
      return;
    }
  }
  // X: the dock takes the D-pad (the menu button of the DS-era games).
  if ((down & KEY_X) && !(held & KEY_SELECT) && dock_enabled()) {
    dock_focus_ = !dock_focus_;
    if (dock_focus_) ui_.focus(screens::DockPanel::kPartyId);
  }
  if (!dock_enabled()) dock_focus_ = false;
  // Testing shortcuts, only with Options > Debug tools on.
  if (options_.show_perf) {
    const bool free = !world_.event_running() && !world_.message().active;
    if ((held & KEY_SELECT) && (down & KEY_L) && free) {  // SELECT+L: Bill's PC
      pc_scr_.open(&state_, &mons_, &battlers_);
      painter_.clear_text();
      stack_.push(&pc_scr_, ui_);
      return;
    }
    if ((held & KEY_SELECT) && (down & KEY_R) && free) {  // SELECT+R: a test Poké Mart
      static const char* const kStock[] = {"POKEBALL", "POTION", "ANTIDOTE", "PARLYZHEAL", "REPEL", "ESCAPEROPE",
                                           "SUPERPOTION", "AWAKENING"};
      uint32_t stock[8];
      for (int i = 0; i < 8; ++i) stock[i] = symbol_hash(kStock[i]);
      mart_scr_.open(&state_, &scripts_, stock, 8, false, "");
      painter_.clear_text();
      stack_.push(&mart_scr_, ui_);
      return;
    }
    if ((down & KEY_R) && !(held & KEY_SELECT)) start_on(map_index_ + 1);
    if ((down & KEY_L) && !(held & KEY_SELECT)) start_on(map_index_ - 1);
    if ((down & KEY_B) && (held & KEY_SELECT)) overlay_ = !overlay_;
    if ((down & KEY_X) && (held & KEY_SELECT) && !world_.event_running()) state_.player_character ^= 1;
  }
  update_clock();
  world::PlayerInput in;
  const bool box = msg_box_.update(world_, down, held);
  const bool walk = !box && !dock_focus_;
  in.dir = walk ? read_dir(down, held) : 0;
  // Default Movement: B runs, or with "Running" B walks ($PokemonSystem.runstyle).
  in.run = walk && (((held & KEY_B) != 0) != (options_.run_style != 0));
  in.action = walk && (down & KEY_A) != 0;
  in.action_held = walk && (held & KEY_A) != 0;
  in.back = walk && (down & KEY_B) != 0;
  world_.update(in);
  world::TextRequest text;
  if (world_.take_text_request(&text)) {
    keyboard_.open(text.prompt, text.initial, text.min_len, text.max_len, text.fallback[0] ? text.fallback : text.initial);
    keyboard_for_world_ = true;
    swallow_input_ = true;
    painter_.clear_text();
    stack_.push(&keyboard_, ui_);
    return;
  }
  world::MartRequest mart;
  if (world_.take_mart_request(&mart)) {
    mart_scr_.open(&state_, &scripts_, mart.stock, mart.count, mart.cant_sell, mart.speech, mart.points);
    mart_for_world_ = true;
    swallow_input_ = true;
    painter_.clear_text();
    stack_.push(&mart_scr_, ui_);
    return;
  }
  world::GameRequest game;
  if (world_.take_game_request(&game)) {
    using K = world::GameRequest::Kind;
    if (game.kind == K::Rest) {  // pbSaveInProgress: at the counter, facing it
      const auto& f = state_.frontier;
      if (!save_game_at(f.map, f.x, f.y, world::kUp)) world_.set_status("%s", "Saving failed.");
      world_.finish_game();
      return;
    }
    if (game.kind == K::Title) {
      world_.finish_game();
      audio_.stop_bgm();
      scan_slots();
      open_launch();
      return;
    }
    if (game.kind == K::Hatch) {
      hatch_scr_.open(&mons_, &state_.party.mons[game.slot], game.new_species, &battlers_, &Overworld::hatch_sound, this);
      game_for_world_ = true;
      swallow_input_ = true;
      painter_.clear_text();
      stack_.push(&hatch_scr_, ui_);
      return;
    }
    if (game.kind == K::Trade) {
      traded_ = game.sent;
      std::snprintf(trader_, sizeof trader_, "%s", game.trader);
      trade_scr_.open(&mons_, &traded_, &state_.party.mons[game.slot], state_.player_name, state_.trainer_id, trader_,
                      &battlers_, &Overworld::trade_sound, this);
      game_for_world_ = true;
      swallow_input_ = true;
      painter_.clear_text();
      stack_.push(&trade_scr_, ui_);
      return;
    }
    if (game.kind == K::Cards) {
      card_scr_.open(&state_, &scripts_.cards(), game.cards, game.card_count, game.price);
      game_for_world_ = cards_for_world_ = true;
      swallow_input_ = true;
      painter_.clear_text();
      stack_.push(&card_scr_, ui_);
      return;
    }
    if (game.kind == K::TownMap) {
      town_map_.open(screens::TownMapScreen::Mode::View, "Town Map");
      game_for_world_ = true;
      swallow_input_ = true;
      painter_.clear_text();
      stack_.push(&town_map_, ui_);
      return;
    }
    if (game.kind == K::Randomizer) {
      randomizer_scr_.open(&state_, false);
      game_for_world_ = true;
      swallow_input_ = true;
      painter_.clear_text();
      stack_.push(&randomizer_scr_, ui_);
      return;
    }
    if (game.kind == K::Wear) {
      wear_scr_.open(&state_, &scripts_.wear(), game.wear_mode, game.wear, game.cards, game.card_count, game.free);
      game_for_world_ = wear_for_world_ = true;
      swallow_input_ = true;
      painter_.clear_text();
      stack_.push(&wear_scr_, ui_);
      return;
    }
    if (game.kind == K::HallOfFame || game.kind == K::Credits || game.kind == K::Save) {
      game_for_world_ = true;
      swallow_input_ = true;
      painter_.clear_text();
      if (game.kind == K::HallOfFame) {
        hall_scr_.open(&mons_, &state_, &battlers_,
                       [](uint32_t id, void* self) { static_cast<Overworld*>(self)->audio_.play_cry(static_cast<int>(id), 100); },
                       this);
        stack_.push(&hall_scr_, ui_);
      } else if (game.kind == K::Credits) {
        launch_music(Music::Credits);
        credits_scr_.open(credits_text_, credits_len_, &battlers_, 151, state_.mon_rng.next(), nullptr);
        stack_.push(&credits_scr_, ui_);
      } else {
        save_scr_.open(screens::SaveSummary::of(state_, map_name_), this, has_save_);
        stack_.push(&save_scr_, ui_);
      }
      return;
    }
    if (!painter_.load_art(game_art_.data, game_art_.size)) {  // no art or no texture memory: the event goes on
      world_.finish_game();
      return;
    }
    game_for_world_ = true;
    swallow_input_ = true;
    painter_.clear_text();
    if (game.kind == world::GameRequest::Kind::Slots) {
      slot_machine_.open(&state_, game.difficulty);
      stack_.push(&slot_machine_, ui_);
    } else {
      voltorb_flip_.open(&state_);
      stack_.push(&voltorb_flip_, ui_);
    }
    return;
  }
  world::World::SelectionRequest sel;
  if (world_.take_selection_request(&sel)) {
    sel_scr_.open(&mons_, &state_.party, &battlers_, sel.min, sel.max, sel.can_cancel, sel.allowed, sel.fainted_ok);
    sel_for_world_ = true;
    swallow_input_ = true;
    painter_.clear_text();
    stack_.push(&sel_scr_, ui_);
    return;
  }
  if (world_.take_pc_request()) {
    pc_menu_scr_.open(&state_, &scripts_, &mons_, &battlers_, world_.own_pc());
    pc_for_world_ = true;
    swallow_input_ = true;
    painter_.clear_text();
    stack_.push(&pc_menu_scr_, ui_);
    return;
  }
  world::WildEncounter wild;
  if (world_.take_wild_encounter(&wild) && state_.party.able_count() > 0) {
    if (start_battle(world::World::wild_request(wild))) return;
  }
  world::BattleRequest req;
  if (world_.take_battle_request(&req)) {
    // pbMissingTrainer and friends: the event goes on as if undecided.
    if (start_battle(req)) return;
    world_.finish_battle(req, 0);
  }
  autosave();
  const world::Player& p = world_.player();
  const int map_id = world_.current() ? world_.current()->map_id : -1;
  if (p.x != last_x_ || p.y != last_y_ || map_id != last_map_ ||
      (world_.status()[0] && world_.status_age() == 0))
    refresh_text();
}

void Overworld::sync_slots() {
  const int cur = world_.current_slot();
  for (int i = 0; i < world::World::kMaxSlots; ++i) {
    world::MapSlot& s = world_.slot(i);
    if (s.used && gen_[i] == s.generation) continue;
    if (!s.used && gen_[i] == 0) continue;
    tiles_[i].unload();
    chars_[i].unload();
    gen_[i] = 0;
    if (!s.used) continue;
    if (!tiles_[i].begin(s.map, s.arena) || !chars_[i].begin(s.chars)) {
      std::printf("overworld: no texture memory for map %03d\n", s.map_id);
      tiles_[i].unload();
      chars_[i].unload();
      continue;
    }
    gen_[i] = s.generation;
    std::printf("overworld: map %03d in slot %d (%u KB)\n", s.map_id, i,
                static_cast<unsigned>(s.arena.used() / 1024));
  }
  // Textures: the current map at once (it is on screen, usually behind a
  // fade); neighbours a few rows per frame so crossing an edge never stalls.
  int budget = kUploadRowsPerFrame;
  for (int i = 0; i < world::World::kMaxSlots; ++i) {
    if (!gen_[i]) continue;
    if (i == cur) {
      tiles_[i].upload(1 << 30);
      chars_[i].upload(1 << 30);
      tiles_[i].ensure_minimap();
      continue;
    }
    if (budget <= 0) continue;
    const int t = tiles_[i].pending_rows();
    tiles_[i].upload(budget);
    budget -= t < budget ? t : budget;
    if (budget <= 0) continue;
    const int c = chars_[i].pending_rows();
    chars_[i].upload(budget);
    budget -= c < budget ? c : budget;
  }
}

void Overworld::refresh_text() {
  C2D_TextBufClear(text_buf_);
  const world::MapSlot* c = world_.current();
  const world::Player& p = world_.player();
  char line[192];
  if (c) {
    char name[96];
    world::expand_message(c->map.name(), name, sizeof name, state_);  // "\PN's House"
    std::snprintf(map_name_, sizeof map_name_, "%s", name);
    std::snprintf(line, sizeof line, "%s  (map %03d)", name, c->map_id);
  } else {
    std::snprintf(line, sizeof line, "no map");
  }
  parse(text_buf_, &title_, line);
  int loaded = 0;
  unsigned kb = 0;
  for (int i = 0; i < world::World::kMaxSlots; ++i)
    if (world_.slot(i).used) {
      ++loaded;
      kb += static_cast<unsigned>(world_.slot(i).arena.used() / 1024);
    }
  if (c) {
    std::snprintf(line, sizeof line, "%dx%d tiles  %d events  %d connections\nmaps loaded: %d (%u KB)",
                  c->map.width(), c->map.height(), c->events.count(), c->map.connection_count(), loaded, kb);
  } else {
    line[0] = '\0';
  }
  parse(text_buf_, &info_, line);
  std::snprintf(line, sizeof line,
                "D-pad: walk  B: run  A: talk / next  Y: party (%d)\nL/R: jump to map %d/%d  X: boy/girl\nSELECT: collision  SELECT+Y: debug mon  SELECT+L/R: PC/Mart  START: menu",
                state_.party.count, map_index_ + 1, map_count_);
  parse(text_buf_, &help_, line);
  std::snprintf(line, sizeof line, "%d,%d", p.x, p.y);
  parse(text_buf_, &coords_, line);
  parse(text_buf_, &status_text_, world_.status());
  last_x_ = p.x;
  last_y_ = p.y;
  last_map_ = c ? c->map_id : -1;
}

void Overworld::draw_event(const world::MapSlot& s, int slot, int ev, int cam_x, int cam_y,
                           uint32_t time_ms) const {
  const world::EventState& e = s.ev[ev];
  const world::EventPage pg = s.events.page(e.page);
  const int ex = s.ox * T + e.px() - cam_x, ey = s.oy * T + e.py() - cam_y;
  if (pg.tile != 0xFFFF && e.sheet == pg.sheet) {
    tiles_[slot].draw_tile(pg.tile, ex, ey + e.jump_offset_px(), time_ms);
  } else if (e.sheet != world::kNoSheet) {
    chars_[slot].draw(e.sheet, e.pattern, e.dir, static_cast<float>(ex + T / 2),
                      static_cast<float>(ey + T + e.jump_offset_px()), 0, e.opacity);
  }
}

// Where an animation's middle is on the screen, for z and drawing.
bool Overworld::anim_place(const world::MapAnim& a, const world::MapAnimInfo& info, int cam_x, int cam_y, int* x, int* y,
                           int* z) const {
  const world::MapSlot& s = world_.slot(a.slot);
  int bottom, tall = T;
  if (a.on_tile) {
    if (!s.used || gen_[a.slot] != a.generation) return false;
    *x = (s.ox + a.x) * T - cam_x + T / 2;
    bottom = (s.oy + a.y) * T - cam_y + T;
    *y = bottom;
    // RPG::Sprite#animation_set_sprites: from the picture's middle, so that
    // grass covers the feet of who stands in it.
    const int middle = bottom + (info.cell_count(a.frame) ? info.cell(a.frame, 0).y / 2 : 0);
    *z = a.height == 0 ? 1 : a.height == 1 ? middle + 23 : a.height == 2 ? middle + 40 : 1 << 21;
    return true;
  }
  if (a.ev < 0) {
    const world::Player& p = world_.player();
    *x = p.px() - cam_x + T / 2;
    bottom = p.py() - cam_y + T + p.jump_offset_px();
    tall = player_tex_.frame_h(0);
  } else {
    if (!s.used || gen_[a.slot] != a.generation) return false;
    const world::EventState& e = s.ev[a.ev];
    *x = s.ox * T + e.px() - cam_x + T / 2;
    bottom = s.oy * T + e.py() - cam_y + T + e.jump_offset_px();
    if (e.page >= 0 && e.sheet != world::kNoSheet && s.events.page(e.page).tile == 0xFFFF) tall = chars_[a.slot].frame_h(e.sheet);
  }
  *y = info.position == 0 ? bottom - tall : info.position == 1 ? bottom - tall / 2 : bottom;
  *z = 1 << 21;
  return true;
}

void Overworld::draw_top(C3D_RenderTarget* target, uint32_t time_ms) {
  pictures_.next_frame();
  looks_.next_frame();
  if (drawn_style_ != ui::theme_style()) painter_.drop_pixmaps();  // the last style's pieces: up to 4 MB
  drawn_style_ = ui::theme_style();
  sync_slots();
  C2D_TargetClear(target, C2D_Color32(0, 0, 0, 0xFF));
  C2D_SceneBegin(target);
  const bool ending = stack_.top() && (stack_.top() == &credits_scr_ || stack_.top() == &hall_scr_);
  if ((in_battle_ || ending || phase_ != Phase::Playing) && stack_.top()) {
    stack_.top()->draw_top(painter_);  // the battle, title or ending covers the whole top screen
    if (stack_.top() == &character_ && !character_.on_question()) {
      // Both looks at 1x on the screen's two pads; the chosen one walks.
      for (int g = 0; g < 2; ++g) {
        const bool chosen = character_.female() == (g == 1);
        const ui::Rect pad = screens::CharacterScreen::preview_rect(g == 1);
        const int pattern = chosen ? static_cast<int>(time_ms / 160) & 3 : 0;
        const float x = static_cast<float>(pad.cx()), y = static_cast<float>(pad.y + pad.h - 18);
        if (!painter_.player_walk(character_.look(g == 1), pattern, world::kDown, x, y, 0.5f))
          player_tex_.draw(g * 2, pattern, world::kDown, x, y, 0);
      }
    }
    return;
  }
  if (!ok_ || !world_.current()) {
    C2D_DrawText(&info_, C2D_WithColor | C2D_AlignCenter, kTopW / 2, 110, 0.5f, 0.5f, 0.5f, kWhite);
    return;
  }
  int cam_x, cam_y;
  world_.camera(kTopW, kTopH, &cam_x, &cam_y);
  const int grid_y = floor_div(cam_y, T) * T;  // TilemapRenderer's row grid
  tint_.begin(target, world_.day_tone());

  backdrops_.next_frame();
  battle_art_.next_frame();
  anims_.next_frame();
  {
    const world::MapSlot& s = *world_.current();
    backdrops_.draw_behind(s.backdrop, cam_x - s.ox * T, cam_y - s.oy * T);
  }
  const world::ScreenFx& fx = world_.screen_fx();
  cam_x += static_cast<int>(fx.shake / 2);

  // 1. Priority-0 tiles of every loaded map (z = 0).
  for (int i = 0; i < world::World::kMaxSlots; ++i) {
    const world::MapSlot& s = world_.slot(i);
    if (s.used && gen_[i]) tiles_[i].draw_ground(s.ox * T - cam_x, s.oy * T - cam_y, kTopW, kTopH, time_ms);
  }

  // 2. Priority tile rows and characters, sorted by z like RGSS sprites.
  int n = 0;
  auto push = [&](int z, uint8_t order, uint8_t kind, int slot, int prio, int index) {
    if (n < kMaxItems)
      items_[n++] = DrawItem{z, order, kind, static_cast<uint8_t>(slot), static_cast<uint8_t>(prio),
                             static_cast<int16_t>(index)};
  };
  for (int i = 0; i < world::World::kMaxSlots; ++i) {
    const world::MapSlot& s = world_.slot(i);
    if (!s.used || !gen_[i]) continue;
    const int sy = s.oy * T - cam_y;
    int r0 = floor_div(-sy, T) - 1, r1 = floor_div(kTopH - sy, T) + 1;
    if (r0 < 0) r0 = 0;
    if (r1 > s.map.height()) r1 = s.map.height();
    for (int r = r0; r < r1; ++r) {
      const uint8_t mask = tiles_[i].row_priorities(r);
      for (int p = 1; p <= 5; ++p)
        if (mask & (1u << p)) push(((s.oy + r) * T - grid_y) + p * T + T, 0, 0, i, p, r);
    }
    for (int e = 0; e < s.events.count(); ++e) {
      const world::EventState& ev = s.ev[e];
      if (ev.page < 0 || world_.event_walking_out(i, e)) continue;
      const world::EventPage pg = s.events.page(ev.page);
      if (pg.tile == 0xFFFF && ev.sheet == world::kNoSheet) continue;
      const int ex = s.ox * T + ev.px() - cam_x, ey = s.oy * T + ev.py() - cam_y;
      if (ex < -64 || ex > kTopW + 64 || ey < -16 || ey > kTopH + 96) continue;
      const int ground = ey + T;
      int z = ground;
      if (ev.flags & world::kPageAlwaysOnTop) z = 1 << 20;
      else if (pg.tile != 0xFFFF && ev.sheet == pg.sheet) z = ground + s.map.tile(pg.tile).priority * T;
      else if (chars_[i].frame_h(ev.sheet) > T) z = ground + T - 1;
      push(z, 1, 1, i, 0, e);
    }
  }
  for (int k = 0; k < world::World::kMaxExitWalks; ++k) {
    const world::ExitWalk& w = world_.exit_walk(k);
    if (!w.active || w.outside || gen_[w.slot] != w.generation) continue;
    const int ground = world_.slot(w.slot).oy * T + w.py() - cam_y + T;
    push(chars_[w.slot].frame_h(w.sheet) > T ? ground + T - 1 : ground, 1, 3, w.slot, 0, k);
  }
  if (!world_.player().transparent)
    for (int k = 0; k < state_.follower_count; ++k)
      push(world_.follower(k).py() - cam_y + T + (state_.followers[k].frame_h > T ? T - 1 : 0), 1, 5, 0, 0, k);
  const world::Player& pl = world_.player();
  // Player sheets (player_export.rb): walk and run, then bike and surf, then
  // the board and the surf base of each body shape; then the same underwater.
  constexpr int kDiveSheets = 8 + 15;
  const bool diving = state_.diving, surfing = state_.surfing || diving;
  const int gender = state_.player_character & 1;
  const int sheet = diving ? kDiveSheets + gender : surfing || state_.bicycle ? 4 + gender * 2 + (surfing ? 1 : 0) : gender * 2 + (pl.running ? 1 : 0);
  using LookAction = world::LookPainter::Action;
  const world::Look look = state_.look();
  const LookAction look_action = diving ? LookAction::Dive : surfing ? LookAction::Surf : state_.bicycle ? LookAction::Bike
                                 : pl.running ? LookAction::Run : LookAction::Walk;
  if (looks_.ok()) looks_.prepare(look);
  const int player_h = looks_.ok() ? world::LookPainter::kFrame : player_tex_.frame_h(sheet);
  const int base_sheet = (diving ? kDiveSheets + 2 : 8) + state_.surf_shape;
  constexpr int kSurfDrop = 8;  // spriteoffset: surf sprites sit half a tile lower
  const int psx = pl.px() - cam_x, psy = pl.py() - cam_y;
  if (!pl.transparent && pl.opacity) push(psy + T + (player_h > T ? T - 1 : 0), 2, 2, 0, 0, 0);
  for (int k = 0; k < world::World::kMaxAnims; ++k) {
    const world::MapAnim& a = world_.map_anim(k);
    world::MapAnimInfo info;
    int x, y, z;
    if (!a.id || a.frame < 0 || !world_.anim_data().get(a.id, &info) || !anim_place(a, info, cam_x, cam_y, &x, &y, &z)) continue;
    push(z, 3, 4, 0, 0, k);
  }
  // Insertion sort: stable, no allocation, n is a few hundred at most.
  for (int i = 1; i < n; ++i) {
    const DrawItem it = items_[i];
    int j = i - 1;
    while (j >= 0 && (items_[j].z > it.z || (items_[j].z == it.z && items_[j].order > it.order))) {
      items_[j + 1] = items_[j];
      --j;
    }
    items_[j + 1] = it;
  }
  for (int i = 0; i < n; ++i) {
    const DrawItem& it = items_[i];
    const world::MapSlot& s = world_.slot(it.slot);
    switch (it.kind) {
      case 0:
        tiles_[it.slot].draw_row(it.index, it.prio, s.ox * T - cam_x, s.oy * T - cam_y, kTopW, time_ms);
        break;
      case 1:
        draw_event(s, it.slot, it.index, cam_x, cam_y, time_ms);
        break;
      case 4: {
        const world::MapAnim& a = world_.map_anim(it.index);
        world::MapAnimInfo info;
        int x, y, z;
        if (world_.anim_data().get(a.id, &info) && anim_place(a, info, cam_x, cam_y, &x, &y, &z)) anims_.draw(a.id, info, a.frame, x, y);
        break;
      }
      case 3: {
        const world::ExitWalk& w = world_.exit_walk(it.index);
        chars_[it.slot].draw(w.sheet, w.pattern, w.dir, static_cast<float>(s.ox * T + w.px() - cam_x + T / 2),
                             static_cast<float>(s.oy * T + w.py() - cam_y + T), 0, w.opacity);
        break;
      }
      case 5: {
        const world::GameState::Follower& f = state_.followers[it.index];
        const world::FollowerWalk& w = world_.follower(it.index);
        const int row = w.dir / 2 - 1;  // down, left, right, up
        pictures_.draw_part(f.picture, static_cast<float>(w.px() - cam_x + T / 2 - f.frame_w / 2),
                            static_cast<float>(w.py() - cam_y + T + w.jump_offset_px() - f.frame_h), w.pattern * f.frame_w,
                            row * f.frame_h, f.frame_w, f.frame_h, 0.5f);
        break;
      }
      default: {
        const int foot = psy + T + pl.jump_offset_px() + (surfing ? kSurfDrop + world_.surf_bob() : 0);
        int bx, by;
        if (world_.surf_base(&bx, &by) && base_sheet < player_tex_.sheet_count())
          player_tex_.draw(base_sheet, world_.surf_pattern(), pl.dir, static_cast<float>(bx - cam_x + T / 2),
                           static_cast<float>(by - cam_y + T + kSurfDrop + world_.surf_bob()), 0, 255, 0);
        int clip = 0, door_px;
        if (world_.door_clip_y(&door_px)) clip = (door_px - cam_y) - (foot - player_h);
        if (!looks_.draw(look, look_action, pl.pattern, pl.dir, static_cast<float>(psx + T / 2), static_cast<float>(foot),
                         pl.bush_depth_px, pl.opacity, clip))
          player_tex_.draw(sheet, pl.pattern, pl.dir, static_cast<float>(psx + T / 2), static_cast<float>(foot),
                           pl.bush_depth_px, pl.opacity, clip);
        break;
      }
    }
  }

  tint_.end(target);

  if (overlay_) {
    for (int ty = floor_div(cam_y, T); ty <= floor_div(cam_y + kTopH, T); ++ty)
      for (int tx = floor_div(cam_x, T); tx <= floor_div(cam_x + kTopW, T); ++tx) {
        int si, lx, ly;
        if (!world_.locate(tx, ty, &si, &lx, &ly)) continue;
        bool open = false;
        for (int d : {world::kDown, world::kLeft, world::kRight, world::kUp}) open |= world_.player_can_pass(tx, ty, d);
        if (!open)
          C2D_DrawRectSolid(static_cast<float>(tx * T - cam_x), static_cast<float>(ty * T - cam_y), 0.5f, T, T,
                            kBlocked);
      }
  }
  for (int i = 0; i < world::World::kMaxSlots; ++i)
    if (const world::MapSlot& s = world_.slot(i); s.used) backdrops_.draw_over(s.backdrop, cam_x - s.ox * T, cam_y - s.oy * T);
  weather_.update(state_.weather, state_.weather_power, cam_x, cam_y);
  weather_.draw(cam_x, cam_y);
  draw_darkness();
  int r, g, b, gray;
  weather_.tone(&r, &g, &b);
  draw_tone(r, g, b);
  world_.tone(&r, &g, &b, &gray);
  draw_tone(r, g, b);
  pictures_.draw(state_.pictures);
  if (fx.flash >= 1)
    C2D_DrawRectSolid(0, 0, 0.5f, kTopW, kTopH, C2D_Color32(fx.flash_rgb[0], fx.flash_rgb[1], fx.flash_rgb[2], static_cast<u8>(fx.flash)));
  if (const uint8_t a = weather_.flash()) C2D_DrawRectSolid(0, 0, 0.5f, kTopW, kTopH, C2D_Color32(255, 255, 255, a));
  if (const int left = world_.timer_seconds(); left >= 0) {
    char clock[12];
    std::snprintf(clock, sizeof clock, "%02d:%02d", left / 60, left % 60);
    painter_.text(kTopW - 8, 6, clock, 0.7f, 0xFFFFFFFFu, ui::Align::Right, 0.6f);
  }
  if (const uint8_t a = world_.fade_alpha())
    C2D_DrawRectSolid(0, 0, 0.5f, kTopW, kTopH, C2D_Color32(0, 0, 0, a));
  if (!world_.message().active && options_.show_perf) {
    C2D_DrawRectSolid(0, 0, 0.5f, kTopW, 18, kHudBg);
    C2D_DrawText(&title_, C2D_WithColor, 4, 2, 0.5f, 0.5f, 0.5f, kWhite);
    C2D_DrawText(&coords_, C2D_WithColor | C2D_AlignRight, kTopW - 4, 2, 0.5f, 0.5f, 0.5f, kAccent);
  }
  // Fishing: the dots over the player while waiting, "!" at a bite.
  if (const int dots = world_.fishing_dots(); dots >= 0) {
    char wait[16] = "Oh! A bite!";
    if (!world_.fishing_bite()) std::snprintf(wait, sizeof wait, "%.*s", dots + 1, "............");
    painter_.rect(kTopW / 2 - 60, 178, 120, 28, 0x101828E0, 0.6f);
    painter_.text(kTopW / 2, 183, wait, 0.55f, 0xFFFFFFFFu, ui::Align::Center, 0.61f);
  }
  draw_quiz();
  if (uint16_t body, head; world_.artwork(&body, &head)) draw_picture(body, head, false);
  if (autosave_note_ > 0) {
    --autosave_note_;
    const ui::Rect r = screens::rect_of(kTopW - 124, 6, 118, 24);
    ui::draw_panel(painter_, r, false, 0.6f);
    painter_.text(r.cx(), r.y + 5, autosaved_ ? "Game saved" : "Autosave failed", 0.45f,
                  autosaved_ ? ui::theme().text : ui::theme().danger, ui::Align::Center, 0.61f);
  }
  msg_box_.draw(world_);
  if (ui::Screen* scr = stack_.top()) scr->draw_top(painter_);
}

// A Pokémon in a window above the text.
void Overworld::draw_picture(uint16_t body, uint16_t head, bool hidden) {
  constexpr float kX = 116, kY = 6, kW = 168, kH = 160;
  painter_.rect(kX - 2, kY - 2, kW + 4, kH + 4, 0x506080FFu, 0.6f);
  painter_.rect(kX, kY, kW, kH, 0x30384CFFu, 0.61f);
  const int h = battlers_.battler(body, head);
  if (h < 0) return;
  // Doubled when the drawing fits the window that way, never in between.
  const ui::Rect b = battlers_.bounds(h);
  const float s = b.w * 2 <= kW && b.h * 2 <= kH ? 2.0f : 1.0f;
  const float x = kX + (kW - b.w * s) / 2 - b.x * s, y = kY + (kH - b.h * s) / 2 - b.y * s;
  if (hidden) painter_.battler_shape(h, x, y, s, 0.62f);
  else painter_.battler(h, x, y, s, false, 0.62f);
}

// "Guess That Fusion": the fusion in a window above the text, the score and
// the streak in the corner (FusionQuiz#show_fusion_picture, #refresh_streak_ui).
void Overworld::draw_quiz() {
  const world::Quiz& q = world_.quiz();
  if (!q.on) return;
  if (q.shown) draw_picture(q.body, q.head, q.hidden);
  char text[32];
  painter_.rect(kTopW - 96, 4, 92, 38, 0x101828E0u, 0.6f);
  std::snprintf(text, sizeof text, "%d", q.score);
  painter_.text(kTopW - 10, 6, text, 0.55f, 0xFFFFFFFFu, ui::Align::Right, 0.63f);
  std::snprintf(text, sizeof text, "Streak: %d", q.streak);
  painter_.text(kTopW - 10, 23, text, 0.5f, q.streak >= 4 ? 0x64E860FFu : q.streak >= 2 ? 0xD5FECDFFu : 0xB0B8C8FFu,
                ui::Align::Right, 0.63f);
}

// DarknessSprite: black but for a circle around the player with five soft
// steps; 64 of the game's pixels before Flash, 176 after (half of that here).
void Overworld::draw_darkness() {
  if (!state_.dark_map) {
    dark_radius_ = 0;
    return;
  }
  constexpr int kMin = 32, kMax = 88, kTex = 256;
  const float target = state_.flash_used ? kMax : kMin;
  if (state_.darkness_falls) dark_radius_ = 126;
  if (dark_radius_ == 0) dark_radius_ = target;
  if (dark_radius_ > target) dark_radius_ = std::max(target, dark_radius_ - 4.0f / 3);
  if (dark_radius_ < target) dark_radius_ = dark_radius_ + 1 > target ? target : dark_radius_ + 1;
  const int radius = static_cast<int>(dark_radius_);
  if (!dark_tex_.data && !C3D_TexInit(&dark_tex_, kTex, kTex, GPU_A8)) return;
  if (dark_tex_radius_ != radius) {
    dark_tex_radius_ = radius;
    int ring[5];
    for (int i = 0, r = radius * 2; i < 5; ++i, r = r * 9 / 10) ring[i] = r * r;
    u8* out = static_cast<u8*>(dark_tex_.data);
    for (int y = 0; y < kTex; ++y)
      for (int x = 0; x < kTex; ++x) {
        const int dx = 2 * x + 1 - kTex, dy = 2 * y + 1 - kTex, d = dx * dx + dy * dy;
        int in = 0;
        while (in < 5 && d <= ring[in]) ++in;
        // 8x8 tiles in Morton order; the circle is symmetric, so which way up doesn't matter.
        int m = 0;
        for (int b = 0; b < 3; ++b) m |= (x >> b & 1) << (2 * b) | (y >> b & 1) << (2 * b + 1);
        out[(y >> 3) * kTex * 8 + (x >> 3) * 64 + m] = static_cast<u8>(255 * (5 - in) / 5);
      }
    C3D_TexFlush(&dark_tex_);
  }
  static const Tex3DS_SubTexture kSub = {kTex, kTex, 0.0f, 1.0f, 1.0f, 0.0f};
  const float x0 = (kTopW - kTex) / 2.0f, y0 = (kTopH - kTex) / 2.0f;
  C2D_ImageTint tint;
  C2D_PlainImageTint(&tint, C2D_Color32(0, 0, 0, 255), 1.0f);
  C2D_DrawImageAt(C2D_Image{&dark_tex_, &kSub}, x0, y0, 0.5f, &tint, 1.0f, 1.0f);
  C2D_DrawRectSolid(0, 0, 0.5f, x0, kTopH, C2D_Color32(0, 0, 0, 255));
  C2D_DrawRectSolid(x0 + kTex, 0, 0.5f, x0, kTopH, C2D_Color32(0, 0, 0, 255));
}

void Overworld::draw_tone(int r, int g, int b) {
  // Screen colour tone, approximated with one translucent overlay: negative
  // channels darken towards black, positive ones lighten towards white.
  if (r == 0 && g == 0 && b == 0) return;
  const int avg = (r + g + b) / 3;
  const int a = avg < 0 ? -avg : avg;
  auto ch = [&](int c) { return static_cast<u8>(avg < 0 ? (c - avg > 255 ? 255 : (c - avg < 0 ? 0 : c - avg)) : (c > 255 ? 255 : (c < 0 ? 0 : c))); };
  if (a == 0) return;
  C2D_DrawRectSolid(0, 0, 0.5f, kTopW, kTopH, C2D_Color32(ch(r), ch(g), ch(b), static_cast<u8>(a > 255 ? 255 : a)));
}

void Overworld::draw_minimap(const ui::Rect& area) {
  const int cur = world_.current_slot();
  if (cur < 0 || !gen_[cur]) return;
  const world::MapSlot& s = world_.slot(cur);
  const int sc = tiles_[cur].minimap_scale_for(area.w, area.h);
  const world::Player& p = world_.player();
  // A map larger than the panel shows the part around the player.
  const int w = std::min(s.map.width(), area.w / sc), h = std::min(s.map.height(), area.h / sc);
  const int ox = std::clamp(static_cast<int>(p.x) - w / 2, 0, s.map.width() - w);
  const int oy = std::clamp(static_cast<int>(p.y) - h / 2, 0, s.map.height() - h);
  const float mx = static_cast<float>(area.x + (area.w - w * sc) / 2);
  const float my = static_cast<float>(area.y + (area.h - h * sc) / 2);
  tiles_[cur].draw_minimap(mx, my, static_cast<float>(sc), ox, oy, w, h);
  const float dot = sc < 3 ? 3.0f : static_cast<float>(sc);
  C2D_DrawRectSolid(mx + (p.x - ox) * sc - (dot - sc) / 2, my + (p.y - oy) * sc - (dot - sc) / 2, 0.5f, dot, dot, kDot);
}

void Overworld::draw_bottom(C3D_RenderTarget* target) {
  C2D_TargetClear(target, kBottomBg);
  C2D_SceneBegin(target);
  if (!stack_.empty()) {
    ui::InputFrame f = frame_;
    if (swallow_input_) {
      // The A that talked to the clerk (or the NPC asking a name) must not
      // also press the first button of the screen it opened.
      swallow_input_ = false;
      f.down = 0;
      f.act = ui::Act::None;
    }
    ui_.begin(f, painter_);
    stack_.update(ui_);
    ui_.end();
    if (stack_.empty()) painter_.clear_text();
    return;
  }
  // Event messages: tap to continue, choices as buttons (docs/TOUCH_UI.md 5.2).
  const screens::Prompt prompt = msg_box_.prompt(world_);
  if (prompt.mode != screens::Prompt::Mode::None) {
    ui::InputFrame f = frame_;
    if (msg_box_.keys_used()) {
      f.down = 0;
      f.act = ui::Act::None;
    }
    ui_.begin(f, painter_);
    const screens::PromptResult r = choice_.update(ui_, prompt);
    ui_.end();
    if (r.kind == screens::PromptResult::Kind::Advance) msg_box_.advance(world_);
    if (r.kind == screens::PromptResult::Kind::Choose) msg_box_.choose(world_, r.value);
    return;
  }
  // Walking: the dock (docs/TOUCH_UI.md 5.1). Buttons only reach it after X.
  if (phase_ != Phase::Playing) return;
  ui::InputFrame f = frame_;
  if (!dock_focus_) {
    f.down = 0;
    f.act = ui::Act::None;
  }
  screens::DockInfo info;
  char place[64];
  info.map_name = place_line(place, sizeof place);
  for (int b = 0; b < 16; ++b) info.badges += (state_.badges >> b) & 1;
  info.hour = state_.hour;
  info.minute = minute_;
  info.party = &state_.party;
  info.enabled = dock_enabled();
  info.focused = dock_focus_;
  ui_.begin(f, painter_);
  if (!dock_focus_) ui_.focus(ui::kNoId);  // no focus ring while walking
  const screens::DockPanel::Action a = dock_.update(ui_, info, &mons_, &battlers_);
  ui_.end();
  draw_minimap(screens::DockPanel::minimap_rect());
  if (world_.status()[0] && world_.status_age() < 60 * 8)
    C2D_DrawText(&status_text_, C2D_WithColor | C2D_WordWrap, 8, 150, 0.6f, 0.4f, 0.4f, kAccent,
                 static_cast<float>(kBotW - 16));
  using K = screens::DockPanel::Kind;
  switch (a.kind) {
    case K::Party: open_party(); break;
    case K::Summary:
      summary_.open(&mons_, &state_.party, &battlers_, a.index, state_.player_name, state_.trainer_id);
      painter_.clear_text();
      stack_.push(&summary_, ui_);
      dock_focus_ = false;
      break;
    case K::Bag:
      bag_scr_.open(&state_, &scripts_, &mons_, &party_scr_, &battlers_, &fusion_scr_, &evo_screen_, &peer_);
      painter_.clear_text();
      stack_.push(&bag_scr_, ui_);
      dock_focus_ = false;
      break;
    case K::Save:
      save_scr_.open(screens::SaveSummary::of(state_, map_name_), this, has_save_);
      painter_.clear_text();
      stack_.push(&save_scr_, ui_);
      dock_focus_ = false;
      break;
    case K::Leave: dock_focus_ = false; break;
    case K::None: break;
  }
}

// ---------------------------------------------------------------------------
// Audio (D-058)

void Overworld::start_battle_music(const world::BattleRequest& r) {
  // pbGetWildBattleBGM / pbGetTrainerBattleBGM: nextBattleBGM, then the
  // trainer type's music, then the metadata default. A track the pack lacks
  // (gymleader isn't in the game folder) falls back to the default.
  uint32_t key = world_.take_next_battle_bgm();
  audio::Sound probe;
  if (key && !audio_pack_.find(key, &probe)) key = 0;
  if (!key && r.kind != world::BattleRequest::Kind::Wild) {
    key = audio_pack_.trainer_music(r.trainer_type);
    if (key && !audio_pack_.find(key, &probe)) key = 0;
  }
  if (!key)
    key = audio_pack_.default_key(r.kind == world::BattleRequest::Kind::Wild ? audio::Default::WildBgm
                                                                              : audio::Default::TrainerBgm);
  audio_.battle_start(key);
}

// Surfing and cycling have their own music over the map's (pbCueBGM).
void Overworld::play_vehicle_music(audio::Default which) {
  if (const uint32_t key = audio_pack_.default_key(which)) audio_.play_bgm(key);
}

void Overworld::pump_audio() {
  if (!audio_.active()) return;
  world::World::AudioCmd c;
  using K = world::World::AudioCmd::Kind;
  while (world_.take_audio(&c)) {
    switch (c.kind) {
      case K::Bgm: audio_.play_bgm(c.key, c.volume, c.pitch); break;
      case K::BgmFade: audio_.fade_bgm(c.frames); break;
      case K::Bgs: audio_.play_bgs(c.key, c.volume, c.pitch); break;
      case K::BgsFade: audio_.fade_bgs(c.frames); break;
      case K::BgmMemorize: audio_.memorize(); break;
      case K::BgmRestore: audio_.restore(); break;
      case K::Me: audio_.play_me(c.key, c.volume, c.pitch); break;
      case K::MeStop: audio_.stop_me(); break;
      case K::Se: audio_.play_se(c.key, c.volume, c.pitch); break;
      case K::Cry: audio_.play_cry(static_cast<int>(c.key), c.pitch); break;
      case K::MapBgm: audio_.enter_map(music_map_); break;
      case K::SurfBgm: play_vehicle_music(audio::Default::SurfBgm); break;
      case K::BikeBgm: play_vehicle_music(audio::Default::BikeBgm); break;
      case K::DefaultSe: audio_.play_default_se(static_cast<audio::Default>(c.key), c.volume); break;
    }
  }
  if (in_battle_) {
    battle::BattleSession::SoundEvent e;
    using S = battle::BattleSession::Sound;
    while (session_.take_sound(&e)) {
      switch (e.kind) {
        case S::WildVictory: audio_.battle_music(audio_pack_.default_key(audio::Default::WildVictory)); break;
        case S::TrainerVictory: {
          // pbGetTrainerVictoryME: is_gym_leader picks the leader theme.
          const bool leader = std::strstr(foe_trainer_.type_name, "Leader") != nullptr;
          audio_.battle_music(audio_pack_.default_key(leader ? audio::Default::LeaderVictory : audio::Default::TrainerVictory));
          break;
        }
        case S::Capture: audio_.play_default_me(audio::Default::CaptureMe); break;
        case S::Cry: audio_.play_cry(static_cast<int>(e.species), e.pitch); break;
        case S::Effect: audio_.play_se(e.effect, e.volume, e.pitch); break;
        case S::None: break;
      }
    }
  }
  const world::MapSlot* m = world_.current();
  if (phase_ == Phase::Playing && m && (m->map_id != music_map_ || state_.kanto_dark != music_dark_)) {
    music_map_ = m->map_id;
    music_dark_ = state_.kanto_dark;
    if (music_dark_) audio_.play_bgm(audio::sound_key(audio::Cat::Bgm, "ultra_metropolis"));
    else if (state_.surfing) play_vehicle_music(audio::Default::SurfBgm);
    else if (state_.bicycle) play_vehicle_music(audio::Default::BikeBgm);
    else audio_.enter_map(music_map_);
  }
  if (options_.music_volume != applied_music_volume_ || options_.se_volume != applied_se_volume_) {
    applied_music_volume_ = options_.music_volume;
    applied_se_volume_ = options_.se_volume;
    audio_.set_volumes(options_.music_volume, options_.se_volume);
  }
  audio_.update();
}

// ---------------------------------------------------------------------------
// START menu and Options (D-057)

void Overworld::load_options() {
  uint8_t buf[world::Options::kBytes];
  const long n = platform::read_file_into(kOptionsPath, buf, sizeof buf);
  if (n > 0) options_.decode(buf, static_cast<size_t>(n));
  ui::set_theme_style(options_.ui_style);
  msg_box_.set_reveal_per_frame(options_.reveal_per_frame());
}

void Overworld::store_options() {
  uint8_t buf[world::Options::kBytes];
  const size_t n = options_.encode(buf, sizeof buf);
  mkdir("sdmc:/3ds", 0777);
  mkdir("sdmc:/3ds/pif3ds", 0777);
  if (!n || !platform::write_file_atomic(kOptionsPath, buf, n)) std::printf("options: write FAILED\n");
}

// The map's name; in the Safari Zone the steps and balls left, which its signs
// say the pause menu shows.
const char* Overworld::place_line(char* buf, size_t size) const {
  if (!world_.in_safari()) return map_name_;
  std::snprintf(buf, size, "Steps %d/600  Balls %d", static_cast<int>(state_.safari_steps),
                static_cast<int>(state_.safari_balls));
  return buf;
}

void Overworld::open_start_menu() {
  screens::StartMenuInfo info;
  info.player_name = state_.player_name;
  static char place[64];  // the menu keeps the pointer while it is open
  info.map_name = place_line(place, sizeof place);
  info.money = state_.money;
  for (int b = 0; b < 16; ++b) info.badges += (state_.badges >> b) & 1;
  info.play_seconds = state_.play_seconds;
  info.since_save = last_save_seconds_ < 0 ? -1 : static_cast<int32_t>(state_.play_seconds - last_save_seconds_);
  info.party = state_.party.count;
  info.pokedex = state_.has_pokedex;
  info.town_map = town_map_.ready() && state_.item_quantity(symbol_hash("TOWNMAP")) > 0;
  info.quests = screens::QuestLogScreen::has_journal(state_);
  info.state = &state_;
  start_menu_.open(info);
  menu_open_ = true;
  swallow_input_ = true;  // the START press that opened it must not also close it
  dock_focus_ = false;
  painter_.clear_text();
  stack_.push(&start_menu_, ui_);
}

// GameData::Species.play_cry_from_species: a fusion cries with its head's cry.
void Overworld::dex_cry(uint32_t species, void* self) {
  auto* o = static_cast<Overworld*>(self);
  uint16_t body = 0, head = 0;
  if (mon::split_fusion_id(species, o->mons_.nb_pokemon(), &body, &head)) species = head;
  o->audio_.play_cry(static_cast<int>(species));
}

ui::Screen* Overworld::caught_page(const mon::Pokemon& p, void* self) {
  auto* o = static_cast<Overworld*>(self);
  o->dex_scr_.open_entry(&o->mons_, &o->state_, &o->dex_pack_, &o->battlers_, p.species_id(o->mons_.nb_pokemon()),
                         mon::art_pick(p), &dex_cry, self);
  return &o->dex_scr_;
}

void Overworld::after_start_menu() {
  if (options_open_) {
    options_open_ = false;
    msg_box_.set_reveal_per_frame(options_.reveal_per_frame());
    if (options_scr_.changed()) store_options();
    if (state_.difficulty() < state_.lowest_difficulty) {  // PokemonOption_Scene#pbEndScene
      state_.lowest_difficulty = state_.difficulty();
      char text[96];
      std::snprintf(text, sizeof text, "The savefile's lowest selected difficulty was changed to %s.", state_.shown_difficulty());
      world_.notice(text);
    }
    refresh_text();
    return;
  }
  menu_open_ = false;
  using A = screens::StartMenuScreen::Action;
  switch (start_menu_.action()) {
    case A::Party: open_party(); break;
    case A::Dex:
      dex_scr_.open(&mons_, &state_, &dex_pack_, &battlers_, &dex_cry, this);
      painter_.clear_text();
      stack_.push(&dex_scr_, ui_);
      break;
    case A::Map:
      town_map_.open(screens::TownMapScreen::Mode::View, "Town Map");
      painter_.clear_text();
      stack_.push(&town_map_, ui_);
      break;
    case A::Quests:
      quest_scr_.open(&state_, &scripts_);
      painter_.clear_text();
      stack_.push(&quest_scr_, ui_);
      break;
    case A::Bag:
      bag_scr_.open(&state_, &scripts_, &mons_, &party_scr_, &battlers_, &fusion_scr_, &evo_screen_, &peer_);
      painter_.clear_text();
      stack_.push(&bag_scr_, ui_);
      break;
    case A::Save:
      save_scr_.open(screens::SaveSummary::of(state_, map_name_), this, has_save_);
      painter_.clear_text();
      stack_.push(&save_scr_, ui_);
      break;
    case A::Card:
      card_scr_.open(&state_, &scripts_.cards(), nullptr, 0, 0);
      painter_.clear_text();
      stack_.push(&card_scr_, ui_);
      break;
    case A::Options:
      options_scr_.set_update_host(this);
      options_scr_.open(&options_, &state_, &mons_);
      options_open_ = true;
      painter_.clear_text();
      stack_.push(&options_scr_, ui_);
      break;
    case A::SaveAndQuit:
      if (save_game()) wants_exit_ = true;
      else world_.set_status("%s", "Saving failed; the game was not closed.");
      break;
    case A::Quit: wants_exit_ = true; break;
    case A::None: break;
  }
}

}  // namespace pif::app
