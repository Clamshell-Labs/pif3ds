// The world as the event interpreter's host: starting events, parallel and
// autorun processing, messages, and the native calls event scripts make.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#include "audio/pack.h"
#include "core/symbol.h"
#include "mon/balls.h"
#include "mon/breeding.h"
#include "mon/fusion.h"
#include "world/minigames.h"
#include "world/text.h"
#include "world/world.h"

namespace pif::world {

namespace {
int absi(int v) { return v < 0 ? -v : v; }
constexpr int kAutorunCommonTrigger = 1, kParallelCommonTrigger = 2;

// isSinnohPokemon (PokemonUtils.rb): base species ids.
bool from_sinnoh(int id) {
  static constexpr struct { uint16_t lo, hi; } kRanges[] = {
      {254, 275}, {288, 288}, {294, 299}, {305, 308}, {315, 324}, {326, 326}, {332, 332}, {343, 347}, {352, 354},
      {358, 358}, {383, 384}, {388, 389}, {400, 400}, {402, 403}, {429, 429}, {468, 468}, {573, 576}};
  for (const auto& r : kRanges)
    if (id >= r.lo && id <= r.hi) return true;
  return false;
}

// TYPE_EXPERT_TRAINERS and TYPE_EXPERT_REWARDS (051_Wrappers/type_expert.rb).
struct TypeExpert {
  const char *type, *lose_text, *clothes, *clothes2;
};
// The Cinnabar lab's machine (map 209): fossil, Pokémon.
constexpr int kFossilCount = 9;
constexpr const char* kFossils[kFossilCount][2] = {
    {"HELIXFOSSIL", "OMANYTE"}, {"DOMEFOSSIL", "KABUTO"},    {"OLDAMBER", "AERODACTYL"},
    {"ROOTFOSSIL", "LILEEP"},   {"CLAWFOSSIL", "ANORITH"},   {"SKULLFOSSIL", "CRANIDOS"},
    {"ARMORFOSSIL", "SHIELDON"}, {"JAWFOSSIL", "TYRUNT"},    {"SAILFOSSIL", "AMAURA"}};

constexpr TypeExpert kTypeExperts[] = {
    {"ELECTRIC", "What a shocking turn of events!", "urbanelectric", nullptr},
    {"BUG", "I'm bugging out of here!", "bughakama", "bughakamapants"},
    {"FAIRY", "You outshined me!", "mikufairyf", "mikufairym"},
    {"DRAGON", "I shall scale back my plans.", "dragonconqueror", nullptr},
    {"FIGHTING", "I have to throw in the towel.", "fighting", nullptr},
    {"GROUND", "I'm buried under this loss.", "groundcowboy", nullptr},
    {"FIRE", "I guess I got burned out.", "fire", nullptr},
    {"GRASS", "I ran out of sunlight!", "grassexpert", nullptr},
    {"ICE", "I'm skating on thin ice!", "iceoutfit", nullptr},
    {"ROCK", "Looks like I've hit rock bottom...", "temp", nullptr},
    {"WATER", "You really made a splash!", "waterdress", "waterneutral"},
    {"FLYING", "I guess I'm grounded for now.", "flying", nullptr},
    {"DARK", "I guess I'll slip back into the shadows...", "darkoutfit", nullptr},
    {"STEEL", "I was a bit rusty...", "steelworkerF", "steelworkerM"},
    {"PSYCHIC", "I could not foresee this defeat.", "psyshaman", "psyshamanf"},
    {"GHOST", "I can feel myself disappearing into thin air!", "ghostoutfit", nullptr},
    {"POISON", "I got a taste of my own medicine!", "deadlypoisondanger", nullptr},
    {"NORMAL", nullptr, "normal", nullptr}};
const TypeExpert* type_expert(const char* type) {
  for (const TypeExpert& e : kTypeExperts)
    if (std::strcmp(e.type, type) == 0) return &e;
  return nullptr;
}
constexpr int kVarTypeExpertsBeaten = 332, kTypeExpertCount = 18;

// The balls events ask about, as Pokemon::ball has them (battle/capture.cpp).
bool ball_is(const mon::Pokemon& p, uint32_t ball) {
  static constexpr const char* kFrom24[] = {"ROCKETBALL", "GENDERBALL", "TRADEBALL", "ABILITYBALL",
                                            "VIRUSBALL",  "SHINYBALL",  "PERFECTBALL"};
  static_assert(mon::kRocketBall == 24 && mon::kVirusBall == 28);
  const int i = p.ball - mon::kRocketBall;
  return i >= 0 && i < 7 && symbol_hash(kFrom24[i]) == ball;
}

constexpr uint32_t kTeamRocketId = 0x0B0C4E7u;  // the owner of Pokémon Team Rocket hands out

bool starts_with_vowel(const char* s) {
  const char c = static_cast<char>(*s | 0x20);
  return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u';
}
}  // namespace

bool World::find_event(int map_id, int event_id, int* slot, int* index) const {
  if (event_id <= 0) return false;
  for (int i = 0; i < kMaxSlots; ++i) {
    const MapSlot& s = slots_[i];
    if (!s.used || s.map_id != map_id) continue;
    // Events are sorted by id; most maps have a few dozen.
    for (int e = 0; e < s.events.count(); ++e) {
      if (s.events.event(e).id != event_id) continue;
      *slot = i;
      *index = e;
      return true;
    }
  }
  return false;
}

// Interpreter#get_character: -1 player, 0 this event, n event n on the
// interpreter's map. Returns 0 for an event, 1 for the player, -1 if missing.
int World::resolve_target(int target, int map_id, int event_id, int* slot, int* ev) {
  if (target == kCharPlayer) {
    *slot = current_;
    *ev = -1;
    return 1;
  }
  const int id = target == kCharThis ? event_id : target;
  return find_event(map_id, id, slot, ev) ? 0 : -1;
}

// ---------------------------------------------------------------------------
// Starting events

void World::start_event(MapSlot& s, int ev, bool lock) {
  if (main_.running()) return;
  EventState& e = s.ev[ev];
  if (e.page < 0) return;
  const Script code = s.events.script(e.page);
  const EventInfo info = s.events.event(ev);
  if (lock) {
    // Game_Event#lock: face the player (unless the page fixes the direction).
    const int d = dir_toward_player(s, e, false, nullptr);
    if (d) event_turn(e, d);
    e.locked = true;
  }
  if (!code || !main_.start(code, s.map_id, info.id)) {
    if (code) set_status("event %d on map %03d: script too large", info.id, s.map_id);
    e.locked = false;
    return;
  }
  run(main_);  // the first commands run in the frame the event starts
  if (!main_.running()) unlock_main_event();
}

void World::run(Interpreter& in) {
  Interpreter* outer = running_in_;
  running_in_ = &in;
  in.update(*this);
  running_in_ = outer;
}

void World::unlock_main_event() {
  int si, ei;
  if (find_event(main_.map_id(), main_.event_id(), &si, &ei)) slots_[si].ev[ei].locked = false;
}

void World::start_parallel(MapSlot& s, int ev) {
  EventState& e = s.ev[ev];
  for (int i = 0; i < kMaxParallel; ++i) {
    if (parallel_used_[i]) continue;
    parallel_used_[i] = true;
    parallel_slot_[i] = static_cast<uint8_t>(&s - slots_);
    parallel_ev_[i] = static_cast<int16_t>(ev);
    parallel_gen_[i] = s.generation;
    parallel_[i].stop();
    e.parallel = static_cast<int8_t>(i);
    return;
  }
  set_status("too many parallel events on map %03d", s.map_id);
}

void World::stop_parallels(int slot) {
  for (int i = 0; i < kMaxParallel; ++i) {
    if (!parallel_used_[i] || parallel_slot_[i] != slot) continue;
    if (msg_owner_ == &parallel_[i]) msg_owner_ = nullptr;
    parallel_[i].stop();
    parallel_used_[i] = false;
  }
}

void World::check_autorun() {
  if (main_.running() || transferring()) return;
  refresh_if_needed();  // Interpreter#setup_starting_event refreshes first
  if (queued_) {  // the other trainer who spotted the player
    int si, ei;
    if (find_event(current_map(), queued_, &si, &ei)) start_event(slots_[si], ei, true);
    queued_ = 0;
    if (main_.running()) return;
    waiting_ = BattleRequest{};
  }
  // Interpreter#setup_starting_event: autorun events on the current map
  // (events on connected maps start too in Essentials' map factory, but the
  // exported maps only use autorun on the map the player is on).
  MapSlot& s = slots_[current_];
  for (int i = 0; i < s.events.count(); ++i) {
    const EventState& e = s.ev[i];
    if (e.page < 0 || s.events.page(e.page).trigger != kAutorun) continue;
    // Game_Event#start: a page without commands never starts.
    const Script code = s.events.script(e.page);
    if (!code || static_cast<Op>(code.base[0]) == Op::End) continue;
    start_event(s, i, false);
    return;
  }
  // Game_Event#check_event_trigger_auto: an event-touch event starts under a
  // player it was not walked onto by. Once per transfer, where events rely on it.
  if (arrived_) {
    if (player_.x != arrived_x_ || player_.y != arrived_y_) arrived_ = false;
    else if (check_event_trigger_here(1u << kEventTouch)) {
      arrived_ = false;
      return;
    }
  }
  if (!scripts_) return;
  for (int id = 1; id < scripts_->common_count(); ++id) {
    if (scripts_->common_trigger(id) != kAutorunCommonTrigger) continue;
    if (!switch_value(scripts_->common_switch(id), current_map(), 0)) continue;
    if (main_.start(scripts_->common_event(id), current_map(), 0)) {
      run(main_);
      return;
    }
  }
}

void World::update_interpreters() {
  // Parallel-process events (Game_Event#update: restart when finished).
  for (int i = 0; i < kMaxParallel; ++i) {
    if (!parallel_used_[i]) continue;
    MapSlot& s = slots_[parallel_slot_[i]];
    const int ev = parallel_ev_[i];
    if (!s.used || s.generation != parallel_gen_[i] || ev >= s.events.count() || s.ev[ev].parallel != i) {
      if (msg_owner_ == &parallel_[i]) msg_owner_ = nullptr;
      parallel_[i].stop();
      parallel_used_[i] = false;
      continue;
    }
    Interpreter& in = parallel_[i];
    if (!in.running()) in.start(s.events.script(s.ev[ev].page), s.map_id, s.events.event(ev).id);
    run(in);
  }
  // Parallel common events (Game_CommonEvent#update).
  for (int id = 1, k = 0; scripts_ && id < scripts_->common_count() && k < kMaxCommonParallel; ++id) {
    if (scripts_->common_trigger(id) != kParallelCommonTrigger) continue;
    Interpreter& in = common_parallel_[k++];
    if (!switch_value(scripts_->common_switch(id), current_map(), 0)) {
      in.stop();
      continue;
    }
    if (!in.running()) in.start(scripts_->common_event(id), current_map(), 0);
    run(in);
  }
  // Release forced routes whose character went away with its map.
  for (int i = 0; i < kRoutePool; ++i) {
    if (!route_used_[i]) continue;
    bool owned = player_.route.pool == i;
    for (const MapSlot& s : slots_) {
      if (owned || !s.used) continue;
      for (int e = 0; e < s.events.count() && !owned; ++e) owned = s.ev[e].route.pool == i;
    }
    if (!owned) route_used_[i] = false;
  }
  // The map interpreter.
  const bool was_running = main_.running();
  if (was_running) {
    run(main_);
    if (!main_.running()) unlock_main_event();
  }
  if (!main_.running() && !msg_.active) check_autorun();
}

// ---------------------------------------------------------------------------
// Messages

void World::begin_message(Interpreter* owner) {
  msg_.active = true;
  msg_.keep_open = false;
  msg_.choice_count = 0;
  msg_.cancel_value = -1;
  ++msg_.serial;
  msg_owner_ = owner;
}

void World::show_message(const char* text, bool keep_open) {
  begin_message(running_in_);
  msg_.purse = text && std::strstr(text, "\\CN") ? MessageState::Purse::Coins
               : text && (std::strstr(text, "\\G") || std::strstr(text, "\\g")) ? MessageState::Purse::Money
                                                 : MessageState::Purse::None;
  // \me[name] and \se[name] play when the message shows (upstream plays
  // them where the code sits in the text; the stripped text keeps no trace).
  for (const char* p = text; p && *p; ++p) {
    if (p[0] != '\\' || !p[1] || !p[2] || p[3] != '[') continue;
    const char a = static_cast<char>(p[1] | 0x20), b = static_cast<char>(p[2] | 0x20);
    if (b != 'e' || (a != 'm' && a != 's')) continue;
    const char* end = std::strchr(p + 4, ']');
    if (!end) break;
    char name[64];
    const size_t n = static_cast<size_t>(end - (p + 4)) < sizeof name - 1 ? static_cast<size_t>(end - (p + 4)) : sizeof name - 1;
    std::memcpy(name, p + 4, n);
    name[n] = 0;
    if (n) push_audio(AudioCmd{a == 'm' ? AudioCmd::Kind::Me : AudioCmd::Kind::Se,
                               audio::sound_key(a == 'm' ? audio::Cat::Me : audio::Cat::Se, name), a == 'm' ? 100 : 80, 100, 0});
    p = end;
  }
  // \\ch[variable, value of B (counted from 1), choice, choice...]
  const char* ch = text ? std::strstr(text, "\\ch[") : nullptr;
  if (!ch) {
    expand_message(text, msg_.text, sizeof msg_.text, *gs_);
    msg_.keep_open = keep_open;
    return;
  }
  const char* list = ch + 4;
  const char* end = list;
  for (int depth = 1; *end; ++end) {  // the choices may hold \\v[n]
    if (*end == '[') ++depth;
    if (*end == ']' && --depth == 0) break;
  }
  static char raw[MessageState::kTextLen], items[MessageState::kTextLen];
  std::snprintf(raw, sizeof raw, "%.*s%s", static_cast<int>(ch - text), text, *end ? end + 1 : "");
  expand_message(raw, msg_.text, sizeof msg_.text, *gs_);
  std::snprintf(raw, sizeof raw, "%.*s", static_cast<int>(end - list), list);
  expand_message(raw, items, sizeof items, *gs_);
  const char* part[MessageState::kMaxChoices + 2];
  int n = 0;
  for (char* p = items; p && n < MessageState::kMaxChoices + 2;) {
    char* comma = std::strchr(p, ',');
    if (comma) *comma++ = 0;
    while (*p == ' ') ++p;
    part[n++] = p;
    p = comma;
  }
  if (n < 3) return;
  msg_.keep_open = true;
  const int cancel = std::atoi(part[1]);
  show_choices(part + 2, n - 2, cancel > 0 ? cancel - 1 : -1);
  ch_var_ = std::atoi(part[0]);
}

void World::show_choices(const char* const* items, int count, int cancel_value) {
  if (!msg_.active || !msg_.keep_open) {
    begin_message(running_in_);
    msg_.text[0] = 0;
  }
  msg_.keep_open = false;
  ++msg_.serial;
  msg_.choice_count = count < MessageState::kMaxChoices ? count : MessageState::kMaxChoices;
  msg_.cancel_value = cancel_value;
  for (int i = 0; i < msg_.choice_count; ++i)
    expand_message(items[i], msg_.choices[i], sizeof msg_.choices[i], *gs_);
}

void World::close_message(int choice) {
  if (!msg_.active) return;
  msg_.active = false;
  msg_.choice_count = 0;
  if (no_revive_page_ == 1) {
    no_revive_page_ = 2;
    show_message("The first Pokémon in your party will be revived at 1 HP.", false);
    msg_owner_ = nullptr;
    return;
  }
  if (no_revive_page_ == 2) {
    no_revive_page_ = 0;
    say_start_over();
    return;
  }
  if (start_over_pending_) {
    // pbStartOver: Settings::STARTING_OVER_SWITCH tells the nurse (or Mom)
    // to greet the player; then the transfer.
    start_over_pending_ = false;
    gs_->set_switch(1, true);
    remove_followers(false);  // pbRemoveDependencies
    gs_->partner = GameState::Partner{};
    if (gs_->on_trip()) transfer(51, gs_->switch_on(1099) ? 11 : 20, gs_->switch_on(1099) ? 25 : 55, kDown);
    else if (gs_->center_map > 0) transfer(gs_->center_map, gs_->center_x, gs_->center_y, gs_->center_dir);
    else if (home_map_ > 0) transfer(home_map_, home_x_, home_y_, home_dir_);
    if (Interpreter* in = after_start_over_) {
      after_start_over_ = nullptr;
      in->message_closed(after_start_over_result_ ? 0 : 1);
    }
    return;
  }
  if (quiz_.on) {
    quiz_next(choice);
    return;
  }
  if (continue_gift(choice)) return;
  if (field_ != Field::None) {
    field_closed(choice);
    return;
  }
  Interpreter* owner = msg_owner_;
  msg_owner_ = nullptr;
  if (ch_var_ >= 0) {
    gs_->set_variable(ch_var_, choice);
    ch_var_ = -1;
    if (owner) owner->message_closed(-1);
    return;
  }
  if (relearn_at_ >= 0) {  // relearnMove: the moves of the page, "More", "Cancel"
    const int shown = relearn_n_ - relearn_at_ < kRelearnPage ? relearn_n_ - relearn_at_ : kRelearnPage;
    if (choice == shown && relearn_n_ > kRelearnPage) {
      relearn_at_ = relearn_at_ + shown < relearn_n_ ? relearn_at_ + shown : 0;
      msg_owner_ = owner;
      show_relearn_page();
      return;
    }
    const bool picked = choice >= 0 && choice < shown;
    if (picked) relearn_move_ = relearn_[relearn_at_ + choice];
    relearn_at_ = -1;
    if (owner) owner->message_closed(picked ? 1 : 0);
    return;
  }
  if (ball_at_ >= 0) {  // chooseBall: the balls of the page, "More", "Cancel"
    const int shown = ball_n_ - ball_at_ < kBallPage ? ball_n_ - ball_at_ : kBallPage;
    if (choice == shown && ball_n_ > kBallPage) {
      ball_at_ = ball_at_ + shown < ball_n_ ? ball_at_ + shown : 0;
      msg_owner_ = owner;
      show_ball_page();
      return;
    }
    gs_->set_variable(ball_var_, choice >= 0 && choice < shown ? static_cast<int32_t>(balls_[ball_at_ + choice]) : -1);
    ball_at_ = -1;
    if (owner) owner->message_closed(0);
    return;
  }
  if (list_var_ >= 0) {  // pbChooseItemFromList
    gs_->set_variable(list_var_, choice >= 0 && choice < list_n_ ? static_cast<int32_t>(list_items_[choice]) : list_cancel_);
    list_var_ = -1;
  }
  if (owner) owner->message_closed(choice);
}

// Steps from the closed message towards the gift's nickname; the event keeps
// waiting while this returns true.
bool World::continue_gift(int choice) {
  const Gift was = gift_state_;
  gift_state_ = Gift::None;
  const bool hatched = gift_hatched_;
  gift_hatched_ = false;
  if (was == Gift::None || (!msg_owner_ && !hatched) || gift_ < 0 || gift_ >= gs_->party.count) return false;
  const mon::Pokemon& p = gs_->party.mons[gift_];
  mon::Species s;
  if (!mons_ || !mon::compose(*mons_, p.body, p.head, &s)) return false;
  Interpreter* owner = msg_owner_;
  if (was == Gift::Obtained) {
    char buf[96];
    std::snprintf(buf, sizeof buf, hatched ? "Would you like to nickname the newly hatched %s?" : "Would you like to give a nickname to %s?", s.name);
    static const char* const kYesNo[2] = {"Yes", "No"};
    show_message(buf, true);
    msg_owner_ = owner;
    show_choices(kYesNo, 2, 1);
    gift_state_ = Gift::Ask;
    gift_hatched_ = hatched;
    return true;
  }
  if (choice != 0 || text_pending_) return false;
  text_req_ = TextRequest{};
  std::snprintf(text_req_.prompt, sizeof text_req_.prompt, "%s's nickname?", s.name);
  std::snprintf(text_req_.fallback, sizeof text_req_.fallback, "%s", s.name);
  text_req_.max_len = mon::kMaxNameSize;
  text_pending_ = true;
  text_number_ = false;
  text_taken_ = false;
  text_owner_ = owner;
  msg_owner_ = nullptr;
  gift_state_ = Gift::Type;
  return true;
}

// ---------------------------------------------------------------------------
// ScriptHost

bool World::switch_value(int id, int map_id, int event_id) {
  if (scripts_ && scripts_->is_script_switch(id)) {
    const Script s = scripts_->script_switch(id);
    return s && Interpreter::evaluate(s, *this, map_id, event_id) != 0;
  }
  return gs_->switch_on(id);
}

int32_t World::character_value(int target, int field, int map_id, int event_id) {
  if (field == kCharMapId) return current_map();
  int slot, ev;
  const int kind = resolve_target(target, map_id, event_id, &slot, &ev);
  if (kind < 0) return 0;
  if (kind == 1) {
    switch (field) {
      case kCharX: return player_.x;
      case kCharY: return player_.y;
      case kCharDir: return player_.dir;
      default: return 0;  // screen positions and terrain tags: not used by the exported maps
    }
  }
  const EventState& e = slots_[slot].ev[ev];
  switch (field) {
    case kCharX: return e.x;
    case kCharY: return e.y;
    case kCharDir: return e.dir;
    default: return 0;
  }
}

bool World::set_event_position(int target, int mode, int x, int y, int dir, int map_id, int event_id) {
  int slot, ev;
  const int kind = resolve_target(target, map_id, event_id, &slot, &ev);
  if (kind < 0) return false;
  auto face = [](uint8_t& d, int nd) {
    if (nd == kDown || nd == kLeft || nd == kRight || nd == kUp) d = static_cast<uint8_t>(nd);
  };
  if (kind == 1) {
    player_.x = x;
    player_.y = y;
    player_.real_x = x * kSub;
    fx_.away = false;
    fx_.scroll_left = 0;
    player_.real_y = y * kSub;
    if (dir) player_.dir = dir;
    return true;
  }
  EventState& e = slots_[slot].ev[ev];
  if (mode == 2) {  // exchange with another event
    int s2, e2;
    if (resolve_target(x, map_id, event_id, &s2, &e2) != 0 || s2 != slot) return false;
    EventState& o = slots_[slot].ev[e2];
    const int ox = o.x, oy = o.y;
    event_moveto(o, e.x, e.y);
    event_moveto(e, ox, oy);
  } else {
    event_moveto(e, x, y);
  }
  if (!(e.flags & kPageDirectionFix)) face(e.dir, dir);
  return true;
}

void World::erase_event(int map_id, int event_id) {
  int slot, ev;
  if (!find_event(map_id, event_id, &slot, &ev)) return;
  slots_[slot].ev[ev].erased = true;
  setup_page(slots_[slot], ev, -1);
}

bool World::request_transfer(int map_id, int x, int y, int dir, bool fade) {
  if (transferring()) return false;
  transfer(map_id, x, y, dir, fade);
  return true;
}

void World::start_tone(int r, int g, int b, int gray, int frames) {
  const int t[4] = {r, g, b, gray};
  for (int i = 0; i < 4; ++i) {
    tone_target_[i] = t[i] < -255 ? -255 : (t[i] > 255 ? 255 : t[i]);
    if (frames <= 0) tone_[i] = tone_target_[i];
  }
  tone_frames_ = frames > 0 ? frames : 0;
}

void World::advance_tone() {
  if (tone_frames_ <= 0) return;
  // Game_Screen#update: move 1/d of the way each frame.
  for (int i = 0; i < 4; ++i) tone_[i] = (tone_[i] * (tone_frames_ - 1) + tone_target_[i]) / tone_frames_;
  --tone_frames_;
}

void World::tone(int* r, int* g, int* b, int* gray) const {
  *r = tone_[0];
  *g = tone_[1];
  *b = tone_[2];
  *gray = tone_[3];
}

uint32_t World::species_from_value(const Value& v) const {
  if (!mons_ || v.kind == Value::Str) return 0;
  if (v.kind == Value::Int && v.i > 0) {
    const uint32_t id = static_cast<uint32_t>(v.i);
    mon::Species s;
    if (mon::compose_id(*mons_, id, &s)) return id;  // id_number or fusion id
  }
  // Symbol (:PIKACHU). A three-way fusion goes by its game id (999999 on), not its pack number.
  return mon::base_id(mons_->species_by_hash(static_cast<uint32_t>(v.i)));
}

bool World::give_pokemon(Interpreter& in, const Value& species, int level, bool announce, bool party_only,
                         bool as_listed, Value* ret) {
  GameState& gs = *gs_;
  *ret = Value::of_bool(false);
  const uint32_t listed = species_from_value(species);
  const uint32_t id = as_listed ? listed : randomizer_.gift(listed);
  mon::Pokemon p;
  if (!id || !mon::create_pokemon(*mons_, id, level, gs.trainer_id, gs.mon_rng, &p)) {
    report_unsupported("gift Pokemon not in the exported species", species.i);
    return true;
  }
  gs.stamp_obtained(&p, in.map_id());
  mon::Species s;
  mon::compose_id(*mons_, id, &s);
  char buf[128];
  if (gs.party.count >= mon::kPartySize && !party_only && gs.send_to_pc(p)) {
    // A full party: the new one waits in the PC.
    gs.register_owned(p, mons_->nb_pokemon());
    *ret = Value::of_bool(true);
    if (!announce) return true;
    std::snprintf(buf, sizeof buf, "\\PN obtained %s!\\me[Pkmn get] It was sent to the PC.", s.name);
    show_message(buf, false);
    msg_owner_ = &in;
    in.await_message(Interpreter::Await::Fixed, 1);
    return false;
  }
  if (gs.party.count >= mon::kPartySize) {
    if (!announce) return true;
    std::snprintf(buf, sizeof buf, "There's no more room for Pok\xc3\xa9mon!");
    show_message(buf, false);
    msg_owner_ = &in;
    in.await_message(Interpreter::Await::Fixed, 0);
    return false;
  }
  gs.party.add(p);
  gs.register_owned(p, mons_->nb_pokemon());
  gs.touch();
  *ret = Value::of_bool(true);
  if (!announce) return true;
  std::snprintf(buf, sizeof buf, "\\PN obtained %s!\\me[Pkmn get]", s.name);
  show_message(buf, false);
  msg_owner_ = &in;
  gift_state_ = Gift::Obtained;
  gift_ = gs.party.count - 1;
  in.await_message(Interpreter::Await::Fixed, 1);
  return false;
}

// pbGenerateEgg: an egg of this species, for the party or the PC.
bool World::give_egg(Interpreter& in, uint32_t species, Value* ret) {
  mon::Pokemon egg;
  if (!mons_ || !species || !mon::create_egg(*mons_, species, gs_->trainer_id, gs_->mon_rng, &egg)) {
    report_unsupported("egg of a species that isn't exported", static_cast<int>(species));
    return true;
  }
  gs_->stamp_obtained(&egg, in.map_id());
  return keep_egg(in, egg, ret);
}

bool World::keep_egg(Interpreter& in, const mon::Pokemon& egg, Value* ret) {
  *ret = Value::of_bool(true);
  gs_->touch();
  if (gs_->party.add(egg)) return true;
  const bool kept = gs_->send_to_pc(egg);
  *ret = Value::of_bool(kept);
  show_message(kept ? "The egg was transferred to the PC." : "There's no room for the egg in the party or the PC.", false);
  msg_owner_ = &in;
  in.await_message(Interpreter::Await::Fixed, kept ? 1 : 0);
  return false;
}

int32_t World::random(int32_t n) {
  // xorshift32; deterministic so host tests are repeatable.
  rng_ ^= rng_ << 13;
  rng_ ^= rng_ >> 17;
  rng_ ^= rng_ << 5;
  return n > 0 ? static_cast<int32_t>(rng_ % static_cast<uint32_t>(n)) : 0;
}

void World::report_unsupported(const char* what, int code) {
  // Report each distinct thing once (status line + log), not every frame.
  uint32_t h = static_cast<uint32_t>(code) * 2654435761u;
  for (const char* p = what; *p; ++p) h = (h ^ static_cast<uint8_t>(*p)) * 0x01000193u;
  for (int i = 0; i < reported_n_; ++i)
    if (reported_[i] == h) return;
  if (reported_n_ < 32) reported_[reported_n_++] = h;
  char line[48];
  std::snprintf(line, sizeof line, "%s", what);
  for (char* c = line; *c; ++c)
    if (*c == '\n') *c = ' ';
  if (code >= 0) set_status("not supported yet: %s %d", line, code);
  else set_status("not supported yet: %s", line);
}

// ---------------------------------------------------------------------------
// Battles

// Pokemon#heal, which leaves fainted ones alone under "No reviving".
void World::heal(mon::Party* party, bool revive) const {
  for (int i = 0; i < party->count; ++i) {
    mon::Pokemon& p = party->mons[i];
    if (!revive && p.hp == 0) continue;
    p.hp = p.stats[mon::kHp];
    p.status = mon::Status::None;
    p.status_count = 0;
    for (int m = 0; m < mon::kMaxMoves; ++m) {
      mon::MoveInfo mi;
      if (mons_ && p.moves[m] != mon::kNone16 && mons_->move(p.moves[m], &mi))
        p.pp[m] = static_cast<uint8_t>(mi.pp * (5 + p.pp_ups[m]) / 5);
    }
  }
}

void World::heal_party() {
  heal(&gs_->party, !gs_->challenge.no_reviving);
  gs_->touch();
}

// A lost battle that goes on (canLose). With "No reviving" the PC game can leave
// the player without anyone able to fight; as after blacking out, one gets 1 HP.
void World::heal_after_loss() {
  heal_party();
  if (gs_->party.able_count() > 0) return;
  for (int i = 0; i < gs_->party.count; ++i)
    if (!gs_->party.mons[i].egg()) {
      gs_->party.mons[i].hp = 1;
      break;
    }
}

bool BattleRules::set_size(const char* name) {
  static const struct {
    const char* name;
    uint8_t mine, foes;
  } kSizes[] = {{"single", 1, 1}, {"1v1", 1, 1}, {"1v2", 1, 2}, {"2v1", 2, 1}, {"1v3", 1, 3}, {"3v1", 3, 1},
                {"double", 2, 2}, {"2v2", 2, 2}, {"2v3", 2, 3}, {"3v2", 3, 2}, {"triple", 3, 3}, {"3v3", 3, 3}};
  for (const auto& s : kSizes) {
    if (std::strcmp(name, s.name) != 0) continue;
    mine = s.mine;
    foes = s.foes;
    return true;
  }
  return false;
}

void BattleRequest::settle(bool has_partner, int foe_count) {
  const bool room = foe_count > 1 || rules.mine > 1;
  with_partner = has_partner && !rules.no_partner && room && !frontier;
  if (!rules.mine) rules.set_size(with_partner ? "double" : "single");
  if (rules.trio) rules.set_size("1v3");
  if (rules.mine == 1) with_partner = false;  // no place for them (the PC game stops with an error)
}

// setBattleRule: the rules the game's events use, plus "moves" (which of the
// two, up to four moves) and "ability" for the pair setPokemonMoves dresses up.
void World::battle_rule(const Value* args, int argc) {
  const char* rule = argc > 0 && args[0].kind == Value::Str ? args[0].s : "";
  auto is = [rule](const char* name) { return std::strcmp(rule, name) == 0; };
  if (rules_.set_size(rule)) return;
  if (is("birdboss")) rules_.trio = true;
  else if (is("noPartner")) rules_.no_partner = true;
  else if (is("noMoney")) rules_.no_money = true;
  else if (is("noExp")) rules_.no_exp = true;
  else if (is("canLose")) rules_.can_lose = true;
  else if (is("cannotRun")) rules_.cannot_run = true;
  else if (is("ability") && argc > 1) rules_.ability = static_cast<uint32_t>(args[1].i);
  else if (is("moves") && argc > 2)
    for (int i = 2; i < argc && i < 6; ++i) rules_.moves[args[1].i & 1][i - 2] = static_cast<uint32_t>(args[i].i);
  else set_status("battle rule %s is not in this version", rule);
}

BattleRequest World::wild_request(const WildEncounter& e) {
  BattleRequest r;
  r.kind = BattleRequest::Kind::Wild;
  r.species = e.species;
  r.level = e.level;
  r.roamer = e.roamer;
  r.shiny = e.shiny;
  if (e.species2) {
    r.more[0] = e.species2;
    r.more_level[0] = e.level2;
    r.rules.set_size("double");
  }
  return r;
}

// have_double_wild_battle?: always with a partner, now and then in tall grass.
void World::add_second_wild(int type, const EncounterContext& c, WildEncounter* e) {
  if (e->roamer >= 0 || c.shaking_grass || in_safari()) return;
  if (!gs_->partner.type) {
    if (c.able_count <= 1 || !(c.terrain_flags & kDoubleWildEncounters)) return;
    if (encounters_.rng.below(100) >= 30) return;
  }
  WildEncounter second;
  if (!encounters_.choose(type, c, &second)) return;
  e->species2 = second.species;
  e->level2 = second.level;
}

// Game_Player#pbTriggeredTrainerEvents, less the one that is running: the
// event id if exactly one other unbeaten trainer sees the player, or 0.
int World::other_trainer_watching() const {
  const MapSlot& s = slots_[current_];
  int found = 0;
  for (int i = 0; i < s.events.count(); ++i) {
    const EventInfo info = s.events.event(i);
    if (info.id == main_.event_id() || (info.sight & kSightCounter) || !event_sees_player(s, i)) continue;
    if (gs_->self_switch(s.map_id, info.id, 0)) continue;
    if (found) return 0;
    found = info.id;
  }
  return found;
}

// pbTrainerBattle: when a second trainer spotted the player at the same time,
// the first only waits, and the second one's event starts the battle.
bool World::trainer_battle(Interpreter& in, BattleRequest r, Value* ret) {
  const int able = gs_->party.able_count();
  if (!waiting_.trainer_type && &in == &main_ && (able > 1 || (able > 0 && gs_->partner.type))) {
    if (const int other = other_trainer_watching()) {
      waiting_ = r;
      waiting_.waited = main_.event_id();
      queued_ = other;
      *ret = Value::of_bool(false);
      return true;
    }
  }
  if (waiting_.trainer_type == r.trainer_type && std::strcmp(waiting_.trainer_name, r.trainer_name) == 0)
    waiting_ = BattleRequest{};
  if (waiting_.trainer_type) {
    r.second_type = r.trainer_type;
    r.second_version = r.version;
    std::snprintf(r.second_name, sizeof r.second_name, "%s", r.trainer_name);
    std::snprintf(r.second_speech, sizeof r.second_speech, "%s", r.end_speech);
    r.trainer_type = waiting_.trainer_type;
    r.version = waiting_.version;
    std::snprintf(r.trainer_name, sizeof r.trainer_name, "%s", waiting_.trainer_name);
    std::snprintf(r.end_speech, sizeof r.end_speech, "%s", waiting_.end_speech);
    r.waited = waiting_.waited;
    rules_.set_size("double");
    waiting_ = BattleRequest{};
  }
  return request_battle(in, r, ret);
}

bool World::request_battle(Interpreter& in, const BattleRequest& r, Value* ret) {
  const BattleRules rules = rules_;
  rules_ = BattleRules{};
  // pbWildBattleCore / pbTrainerBattleCore skip the battle without an able
  // Pokémon: a win for wild battles, undecided (0) for trainers.
  if (gs_->party.able_count() == 0 || battle_pending()) {
    const bool wild = r.kind == BattleRequest::Kind::Wild;
    gs_->set_variable(r.outcome_var, wild ? 1 : 0);
    *ret = Value::of_bool(wild);
    return true;
  }
  battle_ = r;
  battle_.from_event = true;
  battle_.rules = rules;
  battle_.can_lose |= rules.can_lose;
  battle_.can_run &= !rules.cannot_run;
  battle_taken_ = false;
  battle_owner_ = &in;
  in.await_message(Interpreter::Await::YesNo);
  return false;
}

void World::finish_battle(const BattleRequest& r, int decision) {
  const bool lost = !r.safari && (decision == 2 || decision == 5);
  if (r.kind == BattleRequest::Kind::Wild) {  // Events.onWildBattleEnd, for each of them
    radar_battle_over(r.species, r.level, decision);
    for (int i = 0; i < 2; ++i)
      if (r.more[i]) radar_battle_over(r.more[i], r.more_level[i], decision);
  }
  if (r.outcome_var > 0) gs_->set_variable(r.outcome_var, decision);
  // pbAfterBattle: bad poison becomes regular poison; a loss that was
  // allowed heals the party.
  for (int i = 0; i < gs_->party.count; ++i) gs_->party.mons[i].status_count = 0;
  if (r.frontier) {  // levels and items go back to what they were
    gs_->party = frontier_party_;
    heal_party();
  }
  if (gs_->partner.type && !r.frontier) {  // with a partner, everyone rests after each battle
    heal_party();
    if (mons_) heal(&gs_->partner.party, true);
  }
  if (lost && r.can_lose) heal_after_loss();
  if (decision == 1 && r.kind == BattleRequest::Kind::Trainer && !r.frontier && gs_->autosave_on() &&
      gs_->switch_on(GameState::kSwitchAutosaveWin))
    gs_->autosave_due = true;
  if (decision == 1 && r.waited) gs_->set_self_switch(current_map(), r.waited, 0, true);
  Interpreter* owner = r.from_event ? battle_owner_ : nullptr;
  battle_ = BattleRequest{};
  battle_taken_ = false;
  battle_owner_ = nullptr;
  // pbTrainerBattle: true for a win; pbWildBattle: true unless lost or drawn.
  const bool result = r.kind == BattleRequest::Kind::Trainer ? decision == 1 : !lost;
  gs_->touch();
  if (lost && !r.can_lose) {
    // The event gets its result after the start-over message, as upstream
    // runs pbStartOver inside pbTrainerBattle.
    start_over();
    after_start_over_ = owner;
    after_start_over_result_ = result;
    return;
  }
  if (owner) owner->message_closed(result ? 0 : 1);
  if (r.safari && gs_->safari_balls <= 0) {
    if (decision == 2 || main_.running() || msg_.active) leave_safari();
    else say("Announcer: You're out of Safari Balls! Game over!", Field::SafariOver);
  }
}

void World::finish_text(const char* text) {
  if (!text_pending_) return;
  std::snprintf(text_result_, sizeof text_result_, "%s", text ? text : "");
  Interpreter* owner = text_owner_;
  text_pending_ = text_taken_ = false;
  text_owner_ = nullptr;
  if (quiz_.on) {
    quiz_typed(text_result_);
    return;
  }
  if (gift_state_ == Gift::Type) {
    gift_state_ = Gift::None;
    mon::Species s;
    if (gift_ >= 0 && gift_ < gs_->party.count &&
        mon::compose(*mons_, gs_->party.mons[gift_].body, gs_->party.mons[gift_].head, &s))
      mon::set_nickname(&gs_->party.mons[gift_], s, text_result_);
    if (owner) owner->message_closed(0);
    return;
  }
  if (owner && text_number_) {
    int32_t v = 0;
    for (const char* p = text_result_; *p; ++p)
      if (*p >= '0' && *p <= '9' && v < 100000000) v = v * 10 + (*p - '0');
    owner->await_message(Interpreter::Await::Fixed, v);
    owner->message_closed(0);
    return;
  }
  if (owner) {
    owner->set_await_str(text_result_);
    owner->message_closed(0);
  }
}

void World::finish_mart() {
  if (!mart_pending_) return;
  gs_->mart_price_count = 0;
  if (points_var_ > 0) {  // pointsMart: what is left are the points
    gs_->set_variable(points_var_, gs_->money);
    gs_->money = purse_;
    points_var_ = 0;
  }
  Interpreter* owner = mart_owner_;
  mart_pending_ = mart_taken_ = false;
  mart_owner_ = nullptr;
  if (!owner) return;
  // pbPokemonMart's Quit: "Please come again!", then the script goes on.
  show_message("Please come again!", false);
  msg_owner_ = owner;
}

void World::finish_game() {
  if (!game_pending_) return;
  Interpreter* owner = game_owner_;
  game_pending_ = game_taken_ = false;
  game_owner_ = nullptr;
  gs_->touch();
  if (game_req_.kind == GameRequest::Kind::Hatch) {
    gift_ = game_req_.slot;
    gift_state_ = Gift::Obtained;
    gift_hatched_ = true;
    continue_gift(0);
    return;
  }
  if (!owner) return;
  if (game_req_.kind == GameRequest::Kind::Wear) owner->message_closed(game_accepted_ ? 0 : 1);  // 0 = yes
  else owner->message_closed(game_accepted_ ? 1 : 0);
}

void World::finish_pc() {
  if (!pc_pending_) return;
  Interpreter* owner = pc_owner_;
  pc_pending_ = pc_taken_ = false;
  pc_owner_ = nullptr;
  if (owner) owner->message_closed(0);
}

void World::finish_selection(const int* slots, int n) {
  if (!sel_pending_) return;
  Interpreter* owner = sel_owner_;
  sel_pending_ = sel_taken_ = false;
  sel_owner_ = nullptr;
  GameState& gs = *gs_;
  if (frontier_step_) return finish_frontier_pick(slots, n, owner);
  if (sel_var_ < 0) {  // a move tutor
    tutor_slot_ = n > 0 && slots[0] >= 0 && slots[0] < gs.party.count ? slots[0] : -1;
    sel_var_ = 0;
    if (owner) owner->message_closed(0);
    return;
  }
  if (sel_var_ > 0) {  // pbChoosePokemon: the slot (or -1) and the name go into variables
    const int slot = n > 0 && slots[0] >= 0 && slots[0] < gs.party.count ? slots[0] : -1;
    gs.set_variable(sel_var_, slot);
    if (sel_name_var_ > 0) gs.set_variable_str(sel_name_var_, slot >= 0 ? mon_name(gs.party.mons[slot]) : "");
    sel_var_ = 0;
    if (owner) owner->message_closed(0);
    return;
  }
  if (n > 0 && n != gs.party.count && !gs.selection_active) {
    // $PokemonGlobal.pokemonSelectionOriginalParty = $Trainer.party;
    // $Trainer.party = the chosen ones.
    gs.selection_saved = gs.party;
    mon::Party chosen;
    for (int i = 0; i < n && i < mon::kPartySize; ++i) {
      if (slots[i] < 0 || slots[i] >= gs.selection_saved.count) continue;
      gs.selection_slot[chosen.count] = static_cast<int8_t>(slots[i]);
      chosen.add(gs.selection_saved.mons[slots[i]]);
    }
    gs.party = chosen;
    gs.selection_active = true;
    gs.touch();
  }
  if (owner) owner->message_closed(n > 0 ? 0 : 1);
}

bool World::restore_selection() {
  GameState& gs = *gs_;
  if (!gs.selection_active) return false;
  // Upstream's chosen members are the same objects as in the saved party;
  // here they are copies, so they go back to the slots they came from.
  mon::Party whole = gs.selection_saved;
  for (int i = 0; i < gs.party.count; ++i) {
    const int slot = gs.selection_slot[i];
    if (slot >= 0 && slot < whole.count) whole.mons[slot] = gs.party.mons[i];
  }
  gs.party = whole;
  gs.selection_saved = mon::Party{};
  gs.selection_active = false;
  gs.touch();
  return true;
}

void World::start_over() {
  gs_->set_switch(141, false);  // SWITCH_TEAMED_WITH_ERIKA_SEWERS
  gs_->menu_disabled = false;
  start_over_pending_ = true;
  no_revive_page_ = 0;
  if (gs_->challenge.no_reviving && gs_->party.able_count() == 0) {  // handle_no_reviving_defeat
    heal_after_loss();
    no_revive_page_ = 1;
    show_message("Your challenge options prevent you from reviving Pokémon, but you need to have at least one Pokémon in your party.", false);
    msg_owner_ = nullptr;
    return;
  }
  heal_party();
  say_start_over();
}

void World::say_start_over() {
  if (gs_->on_trip())
    show_message(gs_->switch_on(1100) ? "Hey, are you okay over there? Let me take you back to the dock."
                                      : "Hey, are you okay over there? Let me take you back to the beach.",
                 false);
  else if (gs_->center_map > 0)
    show_message("You scurry back to a Pokémon Center, protecting your exhausted Pokémon from any further harm...",
                 false);
  else
    show_message("You scurry back home, protecting your exhausted Pokémon from any further harm...", false);
  msg_owner_ = nullptr;
}

const char* World::mon_name(const mon::Pokemon& p) const {
  mon::Species s;
  if (!mons_ || !mon::compose(*mons_, p.body, p.head, &s)) return "";
  static char name[mon::kNicknameBytes + 40];  // the species name lives in s
  std::snprintf(name, sizeof name, "%s", mon::display_name(p, s));
  return name;
}

// MoveRelearnerScreen#pbGetRelearnableMoves: level-up moves up to the current
// level that it doesn't know, then the others it once knew.
int World::relearnable(const mon::Pokemon& p, uint16_t* out, int cap) const {
  mon::Species s;
  if (!mons_ || !mon::compose(*mons_, p.body, p.head, &s)) return 0;
  int n = 0;
  for (int i = 0, size = mon::learnset_size(s); i < size; ++i) {
    const mon::LevelMove m = mon::learnset_move(s, i);
    bool skip = m.level > p.level || m.move == mon::kNone16;
    for (uint16_t known : p.moves) skip |= known == m.move;
    for (int k = 0; k < n && k < cap; ++k) skip |= out[k] == m.move;
    if (skip) continue;
    if (n < cap) out[n] = m.move;
    ++n;
  }
  uint16_t old[mon::kMaxLearned];
  for (int i = 0, size = mon::remembered_moves(*mons_, p, old, mon::kMaxLearned); i < size; ++i) {
    bool skip = false;
    for (int k = 0; k < n && k < cap; ++k) skip |= out[k] == old[i];
    if (skip) continue;
    if (n < cap) out[n] = old[i];
    ++n;
  }
  return out && n > cap ? cap : n;
}

void World::show_relearn_page() {
  static char names[kRelearnPage][32];
  const char* ptr[kRelearnPage + 2];
  int n = 0;
  for (int i = relearn_at_; i < relearn_n_ && n < kRelearnPage; ++i, ++n) {
    mon::MoveInfo mi;
    std::snprintf(names[n], sizeof names[n], "%s", mons_->move(relearn_[i], &mi) ? mi.name : "");
    ptr[n] = names[n];
  }
  if (relearn_n_ > kRelearnPage) ptr[n++] = "More";
  ptr[n] = "Cancel";
  show_message("Teach which move?", true);
  show_choices(ptr, n + 1, n);
}

void World::show_ball_page() {
  const char* ptr[kBallPage + 2];
  int n = 0;
  for (int i = ball_at_; i < ball_n_ && n < kBallPage; ++i) {
    const char* name = scripts_ ? scripts_->item_name(balls_[i]) : nullptr;
    ptr[n++] = name ? name : "???";
  }
  if (ball_n_ > kBallPage) ptr[n++] = "More";
  ptr[n] = "Cancel";
  show_message(ball_ask_, true);
  show_choices(ptr, n + 1, n);
}

// listLegendaryPokemonIds (BattleLounge.rb).
bool is_legendary(int dex) {
  static constexpr uint16_t kIds[] = {
    144, 145, 146, 150, 151, 245, 243, 244, 245, 249, 250, 251, 315, 340, 341, 342, 343, 344, 345, 346,
    347, 348, 349, 350, 351, 378, 379, 380, 381};
  for (int id : kIds)
    if (id == dex) return true;
  return false;
}

// A random species of this build (a pack has only the story's species).
int World::random_species(bool legendaries) {
  mon::BaseSpecies s;
  for (int i = 0; mons_ && i < 5000; ++i) {
    const int n = 1 + static_cast<int>(gs_->mon_rng.below(static_cast<uint32_t>(mons_->nb_pokemon())));
    if (mons_->species(static_cast<uint16_t>(n), &s) && (legendaries || !is_legendary(n))) return n;
  }
  return 1;
}

int World::highest_level() const {
  int best = 1;
  for (int i = 0; i < gs_->party.count; ++i)
    if (gs_->party.mons[i].level > best) best = gs_->party.mons[i].level;
  return best;
}

bool World::mon_matches(const char* filter, const mon::Pokemon& p) const {
  mon::Species s;
  if (!mons_ || p.egg() || !mon::compose(*mons_, p.body, p.head, &s)) return false;
  for (const char* f = filter; f && *f;) {
    char arg[40];
    int n = 0;
    const char tag = *f++;
    for (; *f && *f != ';'; ++f)
      if (n < static_cast<int>(sizeof arg) - 1) arg[n++] = *f;
    arg[n] = 0;
    if (*f == ';') ++f;
    bool ok = false;
    switch (tag) {
      case 'T': ok = mons_->type_hash(s.type1) == symbol_hash(arg) || mons_->type_hash(s.type2) == symbol_hash(arg); break;
      case 'L': ok = p.level >= std::atoi(arg); break;
      case 'F':  // a fusion with the species in a variable
        ok = p.fused() && (p.body == gs_->variable(std::atoi(arg)) || p.head == gs_->variable(std::atoi(arg)));
        break;
      case 'D': {  // another species with the same types as the one in a variable
        mon::Species o;
        const int dex = gs_->variable(std::atoi(arg));
        ok = dex > 0 && mon::compose(*mons_, static_cast<uint16_t>(dex), 0, &o) &&
             p.species_id(mons_->nb_pokemon()) != static_cast<uint32_t>(dex) &&
             ((s.type1 == o.type1 && s.type2 == o.type2) || (s.type1 == o.type2 && s.type2 == o.type1));
        break;
      }
      case 'I': {  // the same name as the first of the party
        char first[mon::kNicknameBytes + 40];
        std::snprintf(first, sizeof first, "%s", mon_name(gs_->party.mons[std::max(gs_->party.first(), 0)]));
        ok = std::strcmp(first, mon_name(p)) == 0;
        break;
      }
      case 'S': ok = !p.fused() && p.body == mons_->species_by_hash(symbol_hash(arg)); break;
      case 'C': ok = s.catch_rate <= std::atoi(arg); break;
      case 'P': ok = p.personal_id == static_cast<uint32_t>(gs_->variable(std::atoi(arg))); break;
      case 'M':
        for (uint16_t m : p.moves) ok |= m != mon::kNone16 && m == mons_->move_by_hash(symbol_hash(arg));
        break;
      case 'B': ok = ball_is(p, symbol_hash(arg)); break;
      case 'O':  // one of these; B245H243 is a fusion
        for (const char* q = arg; q && *q; q = std::strchr(q, ',') ? std::strchr(q, ',') + 1 : nullptr) {
          char name[24];
          std::snprintf(name, sizeof name, "%.*s", static_cast<int>(std::strcspn(q, ",")), q);
          int body = 0, head = 0;
          if (std::sscanf(name, "B%dH%d", &body, &head) == 2) ok |= p.body == body && p.head == head;
          else ok |= !p.fused() && p.body == mons_->species_by_hash(symbol_hash(name));
        }
        break;
      case 'G': {  // Pokemon#has_egg_move?
        uint16_t one;
        ok = mon::egg_moves(*mons_, p, &one, 1) > 0;
        break;
      }
      case 'R': ok = relearnable(p, nullptr, 0) > 0; break;
      case 'N': ok = from_sinnoh(p.body) || (p.fused() && from_sinnoh(p.head)); break;
      case 'E': ok = evolve_half(static_cast<int32_t>(p.species_id(mons_->nb_pokemon())), true) == 0 &&
                     evolve_half(static_cast<int32_t>(p.species_id(mons_->nb_pokemon())), false) == 0; break;
      default: break;
    }
    if (!ok) return false;
  }
  return true;
}

// finishTRQuest: also for missions accepted before saves kept them.
void World::finish_rocket_quest(uint32_t quest) {
  GameState& gs = *gs_;
  GameState::Quest* q = gs.find_quest(quest);
  if (!q && gs.quest_count < GameState::kQuests) q = &(gs.quests[gs.quest_count++] = {quest, false});
  if (q) q->done = true;
  gs.set_variable(222, gs.variable(222) - 5);  // karma
  gs.set_variable(286, gs.variable(286) + 1);  // missions done
}

// calculate_pokemon_value (TRQuests.rb).
int World::sale_value(const mon::Pokemon& p, const mon::Species& s) const {
  int stats = 0;
  for (int b : s.base) stats += b;
  const double score = (255 - s.catch_rate) / 252.0 * 0.5 + (p.level - 1) / 99.0 * 0.2 + (stats - 180) / 540.0 * 0.3;
  double price = 100 + score * (20000 - 100) * 0.4;
  if (p.body > 251 && (!p.fused() || p.head > 251)) price += 3000;  // not from Kanto or Johto
  if (p.fused()) price += 1000;
  return static_cast<int>(price);
}

// calculate_pokemon_weight (PokemonUtils.rb), rounded to a whole number.
int World::contest_weight(const mon::Pokemon& p, int nerf) const {
  mon::BaseSpecies sp;
  if (!mons_ || !mons_->species(p.body, &sp)) return 0;
  int ivs = 0;
  for (uint8_t iv : p.iv) ivs += iv;
  const double base = sp.weight;
  double w = base * (ivs / 186.0 * 300 + p.level / 100.0 * 50) / 100;
  if (w > base * 4) w = base * 4;
  if (w < base * 0.5) w = base * 0.5;
  if (w - nerf > base * 0.5) w -= nerf;
  return static_cast<int>(w + 0.5);
}

// generate_weight_contest_entries (CatchingContest.rb): the heavier of two.
int World::contest_entry(uint32_t species, int level, int nerf) {
  int best = 0;
  for (int i = 0; i < 2; ++i) {
    mon::Pokemon p;
    if (!mons_ || !mon::create_pokemon(*mons_, species, level, 0, gs_->mon_rng, &p)) return best;
    const int w = contest_weight(p, nerf);
    if (w > best) best = w;
  }
  return best;
}

// evolveBody / evolveHead (Trainers Rebattle.rb): the species with that half
// evolved (its first evolution), or 0 when the half doesn't evolve. The body
// of a species that isn't fused is the species itself.
uint32_t World::evolve_half(int32_t species, bool body) const {
  if (!mons_ || species <= 0) return 0;
  const uint32_t nb = static_cast<uint32_t>(mons_->nb_pokemon());
  uint16_t b = 0, h = 0;
  const bool fused = mon::split_fusion_id(static_cast<uint32_t>(species), static_cast<int>(nb), &b, &h);
  if (!fused) b = h = static_cast<uint16_t>(species);
  mon::BaseSpecies sp;
  if (!mons_->species(body ? b : h, &sp) || mon::MonData::evolution_count(sp) == 0) return 0;
  const uint32_t to = mon::MonData::evolution(sp, 0).target;
  if (!fused) return to;
  return body ? to * nb + h : b * nb + to;
}

// ---------------------------------------------------------------------------
// Natives (see tools/exporter/lib/pif/natives.rb for the Ruby they stand for)

bool World::call_native(Native id, Interpreter& in, const Value* a, int argc, Value* ret) {
  auto arg = [&](int i) { return i < argc ? a[i] : Value::of_int(0); };
  auto num = [&](int i, int32_t def) { return i < argc && a[i].kind != Value::Str ? a[i].i : def; };
  *ret = Value::of_bool(false);
  GameState& gs = *gs_;
  const int map_id = in.map_id(), event_id = in.event_id();
  char buf[160];

  auto say = [&](const char* text, int32_t result) {  // shows a message; the call returns result
    show_message(text, false);
    msg_owner_ = &in;
    in.await_message(Interpreter::Await::Fixed, result);
    return false;
  };
  auto str_hash = [](const Value& v) { return v.kind == Value::Str && v.s[0] ? symbol_hash(v.s) : 0u; };
  auto allowed_slots = [&](const Value& filter) {
    uint8_t bits = 0;
    for (int i = 0; i < gs.party.count; ++i)
      if (!gs.party.mons[i].egg() && (filter.kind != Value::Str || mon_matches(filter.s, gs.party.mons[i]))) bits |= static_cast<uint8_t>(1u << i);
    return bits;
  };
  auto move_user = [&](uint32_t move) {  // $Trainer.get_pokemon_with_move: a party slot or -1
    const uint16_t m = mons_ ? mons_->move_by_hash(move) : mon::kNone16;
    for (int i = 0; i < gs.party.count && m != mon::kNone16; ++i)
      for (uint16_t k : gs.party.mons[i].moves)
        if (k == m && !gs.party.mons[i].egg()) return i;
    return -1;
  };

  switch (id) {
    // Messages
    case Native::PbMessage:
      show_message(arg(0).kind == Value::Str ? arg(0).s : "", false);
      msg_owner_ = &in;
      in.await_message(Interpreter::Await::Fixed, 0);
      return false;
    case Native::PbConfirmMessage: {
      show_message(arg(0).kind == Value::Str ? arg(0).s : "", true);
      const char* yes_no[2] = {"Yes", "No"};
      show_choices(yes_no, 2, 1);
      msg_owner_ = &in;
      in.await_message(Interpreter::Await::YesNo);
      return false;
    }
    case Native::ObtainBadgeMessage:
      std::snprintf(buf, sizeof buf, "\\PN obtained the %s!", arg(0).kind == Value::Str ? arg(0).s : "badge");
      show_message(buf, false);
      msg_owner_ = &in;
      in.await_message(Interpreter::Await::Fixed, 0);
      return false;
    case Native::PbWait:
      in.wait_frames(num(0, 0) * 3 / 2);  // pbWait counts 40 fps frames
      *ret = Value::of_int(0);
      return true;
    case Native::PbCallBub: case Native::PbCallBubUp: case Native::PbCallBubDown:
      *ret = Value::of_int(0);  // speech bubbles: the plain message box is used instead
      return true;

    // Items
    case Native::PbReceiveItem: case Native::PbItemBall: {
      // (item, quantity, name, [fanfare,] can be randomized)
      const bool ball = id == Native::PbItemBall;
      uint32_t item = static_cast<uint32_t>(num(0, 0));
      if (const int o = ball ? 3 : 4; o >= argc || arg(o).truthy())
        item = randomizer_.item(item, ball ? Randomizer::Source::Found : Randomizer::Source::Given);
      const int qty = num(1, 1) > 0 ? num(1, 1) : 1;
      if (!gs.add_item(item, qty)) return true;  // bag full: false
      const char* name = scripts_ ? scripts_->item_name(item, qty > 1) : nullptr;
      if (!name) name = "item";
      const bool key = scripts_ && scripts_->item_pocket(item) == 8;
      const char* verb = id == Native::PbItemBall ? "found" : "obtained";
      const char* col = key ? "\\c[3]" : "\\c[1]";
      ScriptData::ItemInfo info;
      const bool machine = scripts_ && scripts_->item_info(item, &info) && (info.field_use == 3 || info.field_use == 4);
      mon::MoveInfo mi;
      if (machine && mons_ && mons_->move(mons_->machine_move(item), &mi))
        std::snprintf(buf, sizeof buf, "You %s \\c[1]%s %s\\c[0]!", verb, name, mi.name);
      else if (machine) std::snprintf(buf, sizeof buf, "You %s \\c[1]%s\\c[0]!", verb, name);
      else if (qty > 1) std::snprintf(buf, sizeof buf, "You %s %d %s%s\\c[0]!", verb, qty, col, name);
      else std::snprintf(buf, sizeof buf, "You %s %s %s%s\\c[0]!", verb, starts_with_vowel(name) ? "an" : "a", col, name);
      // pbItemBall / pbReceiveItem: meName "Key item get" or "Item get".
      push_audio(AudioCmd{AudioCmd::Kind::Me, audio::sound_key(audio::Cat::Me, key ? "Key item get" : "Item get"), 100, 100, 0});
      show_message(buf, false);
      msg_owner_ = &in;
      in.await_message(Interpreter::Await::Fixed, 1);
      return false;
    }
    case Native::PokemonBagPbQuantity: *ret = Value::of_int(gs.item_quantity(static_cast<uint32_t>(num(0, 0)))); return true;
    case Native::PokemonBagPbHasItemP: *ret = Value::of_bool(gs.item_quantity(static_cast<uint32_t>(num(0, 0))) > 0); return true;
    case Native::PokemonBagPbStoreItem: *ret = Value::of_bool(gs.add_item(static_cast<uint32_t>(num(0, 0)), num(1, 1))); return true;
    case Native::PokemonBagPbDeleteItem: *ret = Value::of_bool(gs.add_item(static_cast<uint32_t>(num(0, 0)), -num(1, 1))); return true;

    case Native::PbPushThisBoulder: {
      *ret = Value::of_bool(true);
      push_boulder(map_id, event_id);
      return true;
    }
    // Where an Escape Rope leads: one step back from where the player stands.
    case Native::PbCaveEntrance: case Native::PbSetEscapePoint:
      gs.escape_map = map_id;
      gs.escape_x = player_.x - dir_dx(player_.dir);
      gs.escape_y = player_.y - dir_dy(player_.dir);
      gs.escape_dir = 10 - player_.dir;
      gs.touch();
      return true;
    case Native::PbCaveExit: case Native::PbEraseEscapePoint:
      gs.escape_map = 0;
      gs.touch();
      return true;

    // Events and self switches
    case Native::PbSmashThisEvent: {  // pbSmashEvent: it shakes and breaks, then goes
      int slot, ev;
      const uint32_t move = smashed_with_;
      smashed_with_ = 0;
      const int anim = move == symbol_hash("CUT") ? kAnimCutTree : kAnimRockSmash;
      if (!move || !anim_length(anim) || !find_event(map_id, event_id, &slot, &ev)) {
        erase_event(map_id, event_id);
        return true;
      }
      push_audio(AudioCmd{AudioCmd::Kind::Se, audio::sound_key(audio::Cat::Se, anim == kAnimCutTree ? "Cut" : "Rock Smash"), 80, 100, 0});
      const EventState& e = slots_[slot].ev[ev];
      animate_tile(anim, slot, e.x, e.y, 1);
      static const uint8_t kShake[] = {0, kRouteWait, 6, 0, 17, kRouteWait, 6, 0, 18, kRouteWait, 6, 0, 19, kRouteWait, 6, 0, kRouteEnd};
      force_move_route(kCharThis, kShake, sizeof kShake, map_id, event_id);
      smashing_ = {static_cast<int8_t>(slot), static_cast<int16_t>(ev), slots_[slot].generation};
      in.wait_moves();
      return true;
    }
    case Native::PbEraseThisEvent:
      erase_event(map_id, event_id);
      return true;
    case Native::PbSetSelfSwitch: {
      const int ev = num(0, 0);
      const int ch = arg(1).kind == Value::Str && arg(1).s[0] >= 'A' && arg(1).s[0] <= 'D' ? arg(1).s[0] - 'A' : 0;
      const int map = num(3, -1) > 0 ? num(3, -1) : map_id;
      gs.set_self_switch(map, ev, ch, arg(2).truthy());
      *ret = Value::of_bool(true);
      return true;
    }
    case Native::SetTempSwitchOn: case Native::SetTempSwitchOff: case Native::TsOnP: case Native::TsOffP: {
      int slot, ev;
      const char c = arg(0).kind == Value::Str ? arg(0).s[0] : 'A';
      const uint8_t bit = static_cast<uint8_t>(1u << ((c >= 'A' && c <= 'D') ? c - 'A' : 0));
      if (!find_event(map_id, event_id, &slot, &ev)) {
        *ret = Value::of_bool(id == Native::TsOffP);
        return true;
      }
      EventState& e = slots_[slot].ev[ev];
      if (id == Native::SetTempSwitchOn || id == Native::SetTempSwitchOff) {
        e.temp_switches = static_cast<uint8_t>(id == Native::SetTempSwitchOn ? e.temp_switches | bit : e.temp_switches & ~bit);
        gs.touch();
        *ret = Value::of_bool(true);
      } else {
        const bool on = (e.temp_switches & bit) != 0;
        *ret = Value::of_bool(id == Native::TsOnP ? on : !on);
      }
      return true;
    }
    case Native::PbSetEventTime:
      gs.set_self_switch(map_id, event_id, 0, true);
      gs.set_event_time(map_id, event_id, gs.unix_time);
      for (int i = 0; i < argc; ++i) {
        gs.set_self_switch(map_id, num(i, 0), 0, true);
        gs.set_event_time(map_id, num(i, 0), gs.unix_time);
      }
      return true;
    case Native::CooledDownP: case Native::CooledDownDaysP: {
      // Game_Event#expired? / expiredDays? and tsOff?("A").
      int slot, ev;
      int64_t t = 0;
      const bool known = gs.event_time(map_id, event_id, &t);
      bool expired;
      if (id == Native::CooledDownP) expired = known && gs.unix_time > t + num(0, 0);
      else expired = !known || (gs.unix_time / 86400 - t / 86400) >= num(0, 1);
      const bool ts_off = !find_event(map_id, event_id, &slot, &ev) || !(slots_[slot].ev[ev].temp_switches & 1);
      *ret = Value::of_bool(expired && ts_off);
      return true;
    }
    case Native::GetCharacterOnEventP: {
      int slot, ev;
      const int kind = resolve_target(num(0, 0), map_id, event_id, &slot, &ev);
      bool on = false;
      if (kind == 0 && slot == current_) on = slots_[slot].ev[ev].x == player_.x && slots_[slot].ev[ev].y == player_.y;
      *ret = Value::of_bool(on);
      return true;
    }
    case Native::PbNoticePlayer: {
      // Player turns to the event, which then walks up to the player.
      int slot, ev;
      const int target = num(0, 0);
      if (resolve_target(target, map_id, event_id, &slot, &ev) != 0 || slot != current_) return true;
      EventState& e = slots_[slot].ev[ev];
      const int dx = e.x - player_.x, dy = e.y - player_.y;
      int look = player_.dir;
      if (absi(dx) > absi(dy)) look = dx < 0 ? kLeft : kRight;
      else if (dx || dy) look = dy < 0 ? kUp : kDown;
      // "!" first, unless the two stand face to face (pbExclaim).
      const bool face_to_face = absi(dx) + absi(dy) == 1 && player_.dir == look && e.dir == 10 - look;
      const int notice = face_to_face ? 0 : anim_length(kAnimExclaim);
      if (notice) {
        animate_tile(kAnimExclaim, slot, e.x, e.y, 2);
        const uint8_t turn[] = {0, kRouteWait, static_cast<uint8_t>(notice), 0, static_cast<uint8_t>(look == kDown ? 16 : look == kLeft ? 17 : look == kRight ? 18 : 19), kRouteEnd};
        force_move_route(kCharPlayer, turn, sizeof turn, map_id, event_id);
        in.wait_moves();
      } else {
        player_.dir = look;
      }
      const int steps = (absi(dx) + absi(dy)) - 1;
      const int d = dir_toward_player(slots_[slot], e, false, nullptr);
      if (steps > 0 && d && (dx == 0 || dy == 0)) {
        uint8_t route[2 + 16 + 3];
        int n = 0;
        route[n++] = 0;  // flags
        if (notice) {
          route[n++] = kRouteWait;
          route[n++] = static_cast<uint8_t>(notice);
          route[n++] = 0;
        }
        for (int i = 0; i < steps && i < 15; ++i) route[n++] = static_cast<uint8_t>(d == kDown ? 1 : d == kLeft ? 2 : d == kRight ? 3 : 4);
        route[n++] = kRouteEnd;
        force_move_route(target, route, static_cast<size_t>(n), map_id, event_id);
        in.wait_moves();
      }
      return true;
    }
    case Native::Rand: *ret = Value::of_int(random(num(0, 1))); return true;

    // Player and trainer
    case Native::PbChangePlayer: gs.player_character = num(0, 0); gs.touch(); *ret = Value::of_bool(true); return true;
    case Native::TrainerName: *ret = Value::of_str(gs.player_name); return true;
    case Native::InputNumber:
      if (text_pending_) return true;
      text_req_ = TextRequest{};
      std::snprintf(text_req_.prompt, sizeof text_req_.prompt, "Enter a number.");
      text_req_.min_len = 1;
      text_req_.max_len = num(0, 1) > 0 ? num(0, 1) : 1;
      text_pending_ = text_number_ = true;
      text_taken_ = false;
      text_owner_ = &in;
      in.await_message(Interpreter::Await::Fixed, 0);
      return false;
    case Native::PbEnterText:
    case Native::PbEnterNPCName: {
      // pbEnterNPCName(helptext, minlength, maxlength, initialText = "", ...):
      // the app shows the keyboard (take_text_request / finish_text).
      if (text_pending_) {
        *ret = Value::of_str(arg(3).kind == Value::Str ? arg(3).s : "");
        return true;
      }
      text_req_ = TextRequest{};
      char prompt[96];
      expand_message(arg(0).kind == Value::Str ? arg(0).s : "", prompt, sizeof prompt, gs);
      std::snprintf(text_req_.prompt, sizeof text_req_.prompt, "%s", prompt);
      if (arg(3).kind == Value::Str) std::snprintf(text_req_.initial, sizeof text_req_.initial, "%s", arg(3).s);
      text_req_.min_len = num(1, 0) > 0 ? num(1, 0) : 0;
      text_req_.max_len = num(2, 10) > 0 ? num(2, 10) : 32;  // the password prompt passes -1
      text_pending_ = true;
      text_number_ = false;
      text_taken_ = false;
      text_owner_ = &in;
      in.await_message(Interpreter::Await::Str);
      return false;
    }
    case Native::TrainerPokemonCount: case Native::TrainerPokemonPartyLength:
      *ret = Value::of_int(gs.party.count_hatched());
      return true;
    case Native::TrainerAblePokemonCount: *ret = Value::of_int(gs.party.able_count()); return true;
    case Native::TrainerMoney: *ret = Value::of_int(gs.money); return true;
    case Native::AddMoney: {
      int64_t m = static_cast<int64_t>(gs.money) + num(0, 0);
      gs.money = static_cast<int32_t>(m < 0 ? 0 : (m > 999999 ? 999999 : m));
      gs.touch();
      return true;
    }
    case Native::TrainerBadgeCount: case Native::TrainerNumBadges: {
      int n = 0;
      for (int b = 0; b < 16; ++b) n += (gs.badges >> b) & 1;
      *ret = Value::of_int(n);
      return true;
    }
    case Native::TrainerBadgesSetIndex: {
      const int b = num(0, 0);
      if (b >= 0 && b < 16) gs.badges = static_cast<uint16_t>(arg(1).truthy() ? gs.badges | (1u << b) : gs.badges & ~(1u << b));
      gs.touch();
      return true;
    }
    case Native::TrainerHasPokedexSet: gs.has_pokedex = arg(0).truthy(); return true;
    case Native::PbUnlockDex: gs.has_pokedex = true; return true;
    case Native::PokemonGlobalRunningShoesSet: gs.running_shoes = arg(0).truthy(); return true;
    case Native::GameSystemMenuDisabledSet: gs.menu_disabled = arg(0).truthy(); return true;
    case Native::GamePlayerMovingP: *ret = Value::of_bool(player_.moving()); return true;
    case Native::GamePlayerX: *ret = Value::of_int(player_.x); return true;
    case Native::GamePlayerY: *ret = Value::of_int(player_.y); return true;
    case Native::GamePlayerDirection: *ret = Value::of_int(player_.dir); return true;
    case Native::GameMapNeedRefreshSet: gs.touch(); return true;
    case Native::InputPressP: case Native::InputTriggerP: {  // a direction (2, 4, 6, 8) or a symbol; Ctrl is never held
      const uint32_t key = static_cast<uint32_t>(num(0, 0));
      const bool press = id == Native::InputPressP;
      bool on = false;
      if (press && key >= 2 && key <= 8) on = input_.dir == static_cast<int>(key);
      else if (key == symbol_hash("USE")) on = press ? input_.action_held : input_.action;
      else if (key == symbol_hash("BACK")) on = press ? input_.run : input_.back;
      *ret = Value::of_bool(on);
      return true;
    }

    // Time of day (PBDayNight: morning 5-9, day 5-19, afternoon 14-16, evening 17-19, else night)
    case Native::PbGetTimeNow: *ret = Value::of_int(0); return true;
    case Native::PbGetTimeNowHour: *ret = Value::of_int(gs.hour); return true;
    case Native::PbGetTimeNowDay: *ret = Value::of_int(gs.day_of_month); return true;
    case Native::PBDayNightIsNightP: *ret = Value::of_bool(!gs.day()); return true;
    case Native::PBDayNightIsDayP: *ret = Value::of_bool(gs.day()); return true;
    case Native::PBDayNightIsMorningP: *ret = Value::of_bool(gs.day() && gs.hour < 10); return true;
    case Native::PBDayNightIsAfternoonP: *ret = Value::of_bool(gs.day() && gs.hour >= 14 && gs.hour < 17); return true;
    case Native::PBDayNightIsEveningP: *ret = Value::of_bool(gs.day() && gs.hour >= 17); return true;

    // Pokémon. No PC boxes or nicknaming yet (M7): a full party refuses.
    // Oak's starter balls. obtainStarter(i): the game's three, by region or
    // the randomizer's. Species are passed around as id numbers.
    case Native::ObtainStarter: case Native::SetRivalStarter: {
      if (id == Native::ObtainStarter) {
        *ret = Value::of_int(static_cast<int32_t>(randomizer_.starter(num(0, 0))));
        return true;
      }
      // setRivalStarter(body index, head index): VAR_RIVAL_STARTER (250) gets
      // the fusion id, SWITCH_DEFINED_RIVAL_STARTER (840) turns on.
      const int32_t fused = static_cast<int32_t>(randomizer_.rival_starter(num(0, 0), num(1, 0)));
      gs.set_variable(250, fused);
      gs.set_switch(840, true);
      *ret = Value::of_int(fused);
      return true;
    }
    case Native::VIdNumber: case Native::VSpecies: *ret = Value::of_int(num(0, 0)); return true;
    case Native::PlayCryFromSpecies: case Native::PlayCry: {
      // GameData::Species.play_cry_from_species(species, form, volume, pitch):
      // a fusion cries with its head's cry (check_cry_file).
      int32_t v = num(0, 0);
      if (mons_ && (v <= 0 || v >= 0x10000)) v = mons_->species_by_hash(static_cast<uint32_t>(v));
      if (mons_ && v > mons_->nb_pokemon()) v %= mons_->nb_pokemon();
      if (v > 0) push_audio(AudioCmd{AudioCmd::Kind::Cry, static_cast<uint32_t>(v), num(2, 90), num(3, 100), 0});
      *ret = Value::of_int(0);
      return true;
    }
    // Audio (D-058). Names come as strings; pbBGMPlay("") stops the music.
    case Native::PbBGMPlay: case Native::PbMEPlay: case Native::PbSEPlay: {
      const char* name = arg(0).kind == Value::Str ? arg(0).s : "";
      AudioCmd c;
      c.kind = id == Native::PbBGMPlay ? AudioCmd::Kind::Bgm : (id == Native::PbMEPlay ? AudioCmd::Kind::Me : AudioCmd::Kind::Se);
      const audio::Cat cat = id == Native::PbBGMPlay ? audio::Cat::Bgm : (id == Native::PbMEPlay ? audio::Cat::Me : audio::Cat::Se);
      // IF plays victory MEs through pbBGMPlay as "../../Audio/ME/name".
      const bool me_path = std::strstr(name, "Audio/ME/") != nullptr;
      c.key = name[0] ? audio::sound_key(me_path ? audio::Cat::Me : cat, name) : 0;
      c.volume = num(1, id == Native::PbSEPlay ? 80 : 100);
      c.pitch = num(2, 100);
      if (c.kind != AudioCmd::Kind::Bgm && !c.key) {
        *ret = Value::of_int(0);
        return true;
      }
      push_audio(c);
      *ret = Value::of_int(0);
      return true;
    }
    case Native::AudioBgmStop: case Native::PbBGMStop:
      push_audio(AudioCmd{AudioCmd::Kind::BgmFade, 0, 100, 100, 0});
      *ret = Value::of_int(0);
      return true;
    case Native::BgmFadeCmd: case Native::PbBGMFade:  // seconds
      push_audio(AudioCmd{AudioCmd::Kind::BgmFade, 0, 100, 100, num(0, 0) * 60});
      *ret = Value::of_int(0);
      return true;
    case Native::PbBGSPlay: {
      const char* name = arg(0).kind == Value::Str ? arg(0).s : "";
      push_audio(AudioCmd{AudioCmd::Kind::Bgs, name[0] ? audio::sound_key(audio::Cat::Bgs, name) : 0, num(1, 80), num(2, 100), 0});
      *ret = Value::of_int(0);
      return true;
    }
    case Native::BgsFadeCmd:  // seconds
      push_audio(AudioCmd{AudioCmd::Kind::BgsFade, 0, 100, 100, num(0, 0) * 60});
      *ret = Value::of_int(0);
      return true;
    case Native::BgmMemorize: push_audio(AudioCmd{AudioCmd::Kind::BgmMemorize, 0, 100, 100, 0}); *ret = Value::of_int(0); return true;
    case Native::BgmRestore: push_audio(AudioCmd{AudioCmd::Kind::BgmRestore, 0, 100, 100, 0}); *ret = Value::of_int(0); return true;
    case Native::AudioMeStop: case Native::PbMEStop:
      push_audio(AudioCmd{AudioCmd::Kind::MeStop, 0, 100, 100, 0});
      *ret = Value::of_int(0);
      return true;
    case Native::PbPlayDecisionSE: case Native::PbPlayCancelSE: case Native::PbPlayBuzzerSE: {
      const audio::Default d = id == Native::PbPlayDecisionSE ? audio::Default::DecisionSe
                               : id == Native::PbPlayCancelSE ? audio::Default::CancelSe : audio::Default::BuzzerSe;
      push_audio(AudioCmd{AudioCmd::Kind::DefaultSe, static_cast<uint32_t>(d), 80, 100, 0});
      *ret = Value::of_int(0);
      return true;
    }
    case Native::PokemonGlobalNextBattleBGMSet: {
      const char* name = arg(0).kind == Value::Str ? arg(0).s : "";
      next_battle_bgm_ = name[0] ? audio::sound_key(audio::Cat::Bgm, name) : 0;
      *ret = Value::of_int(0);
      return true;
    }
    case Native::SetupStartingOutfit: case Native::IsWearingClothes: case Native::IsWearingHairstyle: case Native::IsWearingHat:
    case Native::WearsHat: case Native::HasClothes: case Native::HasHatP: case Native::UnlockHat: case Native::ObtainClothes:
    case Native::ObtainHat: case Native::PutOnHat: case Native::PutOnClothes: case Native::RandomizeOutfit: case Native::Boutique:
    case Native::ChangeOutfit: case Native::SelectClothesColor: case Native::SelectHatColor: case Native::SelectHairColor:
    case Native::HatStall: case Native::WearShop:
      return wear_call(in, id, a, argc, ret);
    case Native::WearRocketOutfit: gs.wear_rocket_outfit(arg(0).truthy()); return true;
    case Native::IsWearingTeamRocketOutfit: *ret = Value::of_bool(gs.in_rocket_outfit()); return true;
    case Native::PbAddPokemon: case Native::PbAddPokemonID: case Native::PbAddToParty:
      // (species, level, see form, don't randomize)
      return give_pokemon(in, arg(0), num(1, 1), true, id == Native::PbAddToParty, arg(3).truthy(), ret);
    case Native::PbAddPokemonSilent:
      return give_pokemon(in, arg(0), num(1, 1), false, false, false, ret);
    case Native::PbGenerateEgg:
      return give_egg(in, species_from_value(arg(0)), ret);
    case Native::PbDayCareGenerateEgg: {
      mon::Pokemon egg;
      if (!mons_ || !gs.daycare[0].mon.exists() || !gs.daycare[1].mon.exists() ||
          !mon::breed(*mons_, gs.daycare[0].mon, gs.daycare[1].mon, gs.trainer_id,
                      gs.item_quantity(symbol_hash("SHINYCHARM")) > 0, gs.mon_rng, &egg))
        return true;
      gs.stamp_obtained(&egg, in.map_id());
      egg.memo.day_care = true;
      return keep_egg(in, egg, ret);
    }
    case Native::DayCareNoEgg:
      gs.daycare_egg = false;
      gs.daycare_steps = 0;
      return true;
    // Party
    case Native::PbChoosePokemon: {
      // pbChoosePokemon(slot variable, name variable, filter): one Pokémon,
      // fainted ones too; -1 when cancelled.
      if (sel_pending_) return true;
      sel_req_ = SelectionRequest{};
      sel_req_.min = sel_req_.max = 1;
      sel_req_.can_cancel = sel_req_.fainted_ok = true;
      sel_req_.allowed = allowed_slots(arg(2));
      sel_var_ = num(0, 1);
      sel_name_var_ = num(1, 0);
      sel_pending_ = true;
      sel_taken_ = false;
      sel_owner_ = &in;
      in.await_message(Interpreter::Await::Fixed, 0);
      return false;
    }
    case Native::StartTrade:
      return start_trade(in, num(0, -1), species_from_value(arg(1)), num(4, 0), num(5, -1),
                         arg(2).kind == Value::Str ? arg(2).s : "", arg(3).kind == Value::Str ? arg(3).s : "", ret);
    case Native::WonderTrade:
      return wonder_trade(in, arg(0).truthy(), ret);
    case Native::QuizPlay:
      return quiz_start(in, static_cast<uint32_t>(num(0, 0)) == symbol_hash("ADVANCED"), num(1, 3));
    case Native::TradedBattle: {
      // customTrainerBattle(name, class, party, level, speech) with the Pokémon
      // the player traded away; without one (saves from before the trade was
      // kept) a Meowto that Eusine doesn't give back.
      const mon::Pokemon& p = gs.door_mons[GameState::kEusineDoor];
      if (!mons_) return true;
      if (!p.exists()) gs.set_switch(613, true);
      BattleRequest r;
      r.kind = BattleRequest::Kind::Trainer;
      std::snprintf(r.trainer_name, sizeof r.trainer_name, "%s", arg(0).kind == Value::Str ? arg(0).s : "");
      r.trainer_type = static_cast<uint32_t>(num(1, 0));
      std::snprintf(r.end_speech, sizeof r.end_speech, "%s", arg(2).kind == Value::Str ? arg(2).s : "...");
      r.custom[r.custom_count++] = p.exists() ? p.species_id(mons_->nb_pokemon()) : 132u * static_cast<uint32_t>(mons_->nb_pokemon()) + 52u;
      r.force_level = p.exists() ? p.level : 40;
      return request_battle(in, r, ret);
    }
    case Native::TripParty: gs.keep_party(); return true;
    case Native::TripBag: gs.keep_bag(); return true;
    case Native::RestoreBag: gs.return_bag(); return true;
    case Native::PinkanKeep:  // pinkanAddAllCaughtPinkanPokemon: the island's catches wait in the PC
      if (gs.on_trip())
        for (int i = 0; i < gs.party.count; ++i) gs.send_to_pc(gs.party.mons[i]);
      return true;
    case Native::ResetPinkan:
      for (int sw : {1111, 1113, 1100, 1099, 1119}) gs.set_switch(sw, false);
      for (int m : {51, 46, 428, 531}) gs.clear_self_switches(m);
      return true;
    case Native::AddToVar: gs.set_variable(num(0, 0), gs.variable(num(0, 0)) + num(1, 0)); return true;
    // Johto (world_johto.cpp).
    case Native::StrStartsP: case Native::StrFirst: case Native::StrSameAtP: case Native::ShuffleParts:
    case Native::ListCount: case Native::ListTake: case Native::ListDrop: case Native::ItemNames:
    case Native::PlateType: case Native::TypeName: case Native::HiddenPowerName: case Native::SetHiddenPower:
    case Native::PartyIsP: case Native::PartyHasPartP: case Native::IsForeignP: case Native::DisownPokemon:
    case Native::GameStats: case Native::TerrainUnder: case Native::SetSeen:
    case Native::NameSwitch: case Native::EventBlockedP: case Native::StopRoute: case Native::PartyLevel:
    case Native::PlayerToEvent: case Native::PerimeterPos:
      return johto_call(id, map_id, event_id, a, argc, ret);
    // Goldenrod's art gallery (world_gallery.cpp).
    case Native::GalleryNew: case Native::GalleryInfo: case Native::GalleryFrame: case Native::GalleryPick:
    case Native::GalleryArtist: case Native::GalleryBattle: case Native::GalleryFlag: case Native::GalleryStats:
      return gallery_call(in, id, a, argc, ret);
    // The Battle Tower and the Battle Factory (world_frontier.cpp).
    case Native::PbInChallengeP: case Native::BcSet: case Native::BcEligibleP: case Native::BcEntry: case Native::BcStart:
    case Native::BcEnd: case Native::BcCancel: case Native::BcRest: case Native::BcGoOn: case Native::BcDecide:
    case Native::BcGet: case Native::BcAddWin: case Native::BcGoToStart: case Native::BcWins: case Native::BcSpeech:
    case Native::BcGraphic: case Native::BcBattle: case Native::BcRentals: case Native::BcSwaps:
      return frontier_call(in, id, map_id, a, argc, ret);
    case Native::StayOut:  // the event ends here: its door doesn't open
      show_message(arg(0).kind == Value::Str ? arg(0).s : "", false);
      msg_owner_ = nullptr;
      in.stop();
      return true;
    case Native::PickItem: {  // one of "ITEM,ITEM,..." ([...].sample)
      const char* s = arg(0).kind == Value::Str ? arg(0).s : "";
      int n = *s ? 1 : 0;
      for (const char* p = s; *p; ++p) n += *p == ',';
      for (int k = gs.mon_rng.below(n); k > 0; --k) s = std::strchr(s, ',') + 1;
      std::snprintf(buf, sizeof buf, "%.*s", static_cast<int>(std::strcspn(s, ",")), s);
      *ret = Value::of_int(static_cast<int32_t>(symbol_hash(buf)));
      return true;
    }
    case Native::YearNow: *ret = Value::of_int(gs.year); return true;
    case Native::PlayerRunningP: *ret = Value::of_bool(player_.running); return true;
    case Native::SetLotteryNumber: {
      // The same number all day (the game seeds its generator with the date).
      uint32_t h = static_cast<uint32_t>(gs.days) * 2654435761u;
      h ^= h >> 15;
      h *= 2246822519u;
      h ^= h >> 13;
      std::snprintf(buf, sizeof buf, "%05u", static_cast<unsigned>(h & 0xFFFF));
      gs.set_variable_str(num(0, 1), buf);
      return true;
    }
    case Native::Lottery: {  // (number, name, where, digits): the last digits that match a trainer id
      const uint32_t win = arg(0).kind == Value::Str ? static_cast<uint32_t>(std::atoi(arg(0).s)) : static_cast<uint32_t>(num(0, 0));
      const mon::Pokemon* best = nullptr;
      int where = 0, most = 0;
      const auto look = [&](const mon::Pokemon& p, int place) {
        if (!p.exists()) return;
        uint32_t a = p.owner_id & 0xFFFF, b = win;
        int same = 0;
        for (; same < 5 && a % 10 == b % 10; ++same) a /= 10, b /= 10;
        if (same > most) most = same, where = place, best = &p;
      };
      for (int i = 0; i < gs.party.count; ++i) look(gs.party.mons[i], 1);
      for (const mon::Pokemon& p : gs.pc) look(p, 2);
      gs.set_variable_str(num(1, 2), best ? mon_name(*best) : "");
      gs.set_variable(num(2, 3), where);
      gs.set_variable(num(3, 4), most);
      return true;
    }
    // The balls or the elemental plates in the Bag: 0 = none there, -1 = cancelled.
    case Native::ChooseBall: case Native::ChoosePlate: {
      if (ball_at_ >= 0) return true;
      const bool plate = id == Native::ChoosePlate;
      ball_ask_ = plate ? "Select a plate" : "Choose a ball";
      ball_n_ = 0;
      for (int i = 0; i < (plate ? kPlateCount : mon::ball_count()) && ball_n_ < kMaxBalls; ++i) {
        const uint32_t item = plate ? symbol_hash(kPlates[i][0]) : mon::ball_at(i);
        if (item && gs.item_quantity(item) > 0) balls_[ball_n_++] = item;
      }
      ball_var_ = num(0, 4);
      gs.set_variable(ball_var_, 0);
      if (!ball_n_) return true;
      ball_at_ = 0;
      show_ball_page();
      msg_owner_ = &in;
      in.await_message(Interpreter::Await::Fixed, 0);
      return false;
    }
    case Native::BallName: case Native::SwapBall: {
      const int slot = num(0, -1);
      if (slot < 0 || slot >= gs.party.count) return true;
      mon::Pokemon& p = gs.party.mons[slot];
      if (id == Native::SwapBall) {
        const int ball = mon::ball_index(static_cast<uint32_t>(num(1, 0)));
        if (ball >= 0) p.ball = static_cast<uint8_t>(ball);
        gs.touch();
        return true;
      }
      const char* name = scripts_ ? scripts_->item_name(mon::ball_at(p.ball)) : nullptr;
      *ret = Value::of_str(name ? name : "Pok\xC3\xA9 Ball");
      return true;
    }
    case Native::TrainerRemovePokemonAt: {
      const int slot = num(0, -1);
      if (slot < 0 || slot >= gs.party.count) return true;
      // Never the last Pokémon that can fight (Trainer#remove_pokemon_at_index).
      if (gs.party.able_count() - (gs.party.mons[slot].able() ? 1 : 0) <= 0) {
        *ret = Value::of_bool(false);
        return true;
      }
      gs.party.remove(slot);
      gs.touch();
      *ret = Value::of_bool(true);
      return true;
    }
    case Native::PbHasSpeciesP: case Native::HasSpeciesOrFusionP: {
      const uint32_t want = species_from_value(arg(0));
      bool has = false;
      for (int i = 0; i < gs.party.count && want && mons_; ++i) {
        const mon::Pokemon& p = gs.party.mons[i];
        if (p.egg()) continue;
        has |= p.species_id(mons_->nb_pokemon()) == want;
        if (id == Native::HasSpeciesOrFusionP) has |= p.body == want || p.head == want;
      }
      *ret = Value::of_bool(has);
      return true;
    }
    case Native::EvolveBody: case Native::EvolveHead: {
      const uint32_t to = evolve_half(num(0, 0), id == Native::EvolveBody);
      *ret = Value::of_int(to ? static_cast<int32_t>(to) : num(0, 0));
      return true;
    }
    case Native::LeadHappiness: {
      // leadHappiness(name variable, stage variable): the Cerulean rater.
      const int first = gs.party.first();
      if (first < 0) return true;
      static const int kSteps[6] = {1, 50, 100, 150, 200, 255};
      int stage = 0;
      for (int step : kSteps) stage += gs.party.mons[first].happiness >= step;
      gs.set_variable_str(num(0, 2), mon_name(gs.party.mons[first]));
      gs.set_variable(num(1, 3), stage);
      return true;
    }
    case Native::RaisePartyHappiness:
      for (int i = 0; i < gs.party.count; ++i) {
        const int h = gs.party.mons[i].happiness + num(0, 0);
        gs.party.mons[i].happiness = static_cast<uint8_t>(h > 255 ? 255 : h);
      }
      return true;
    case Native::VRealName: case Native::SpeciesName: {
      mon::Species s;
      const uint32_t sp = species_from_value(arg(0));
      static char name[64];
      name[0] = 0;
      if (sp && mon::compose_id(*mons_, sp, &s)) std::snprintf(name, sizeof name, "%s", s.name);
      *ret = Value::of_str(name);
      return true;
    }
    // Pokédex
    case Native::TrainerPokedexSeen: *ret = Value::of_int(gs.dex_seen_count()); return true;
    case Native::TrainerPokedexOwned: *ret = Value::of_int(gs.dex_owned_count()); return true;
    case Native::UnseenHere: {
      // unseenHere(name variable, count variable): grass species of this
      // route not seen yet; the name only when one is left.
      encounter_context();
      uint32_t last = 0;
      int n = 0;
      encounters_.each_species(kEncLand, [&](uint32_t sp) {
        if (gs.dex_seen(sp)) return;
        ++n;
        last = sp;
      });
      mon::BaseSpecies s;
      if (n == 1 && mons_ && mons_->species(static_cast<uint16_t>(last), &s)) gs.set_variable_str(num(0, 1), s.name);
      gs.set_variable(num(1, 2), n);
      return true;
    }
    // Field moves
    case Native::CanFieldMoveP: {
      // canFieldMove?(move, badges, tool): FIELD_MOVES_COUNT_BADGES is on.
      int badges = 0;
      for (int b = 0; b < 16; ++b) badges += (gs.badges >> b) & 1;
      *ret = Value::of_bool(((gs.on_trip() || badges >= num(1, 0)) && move_user(static_cast<uint32_t>(num(0, 0))) >= 0) ||
                            gs.item_quantity(static_cast<uint32_t>(num(2, 0))) > 0);
      return true;
    }
    case Native::FieldMoveUsed: {
      const uint32_t move = static_cast<uint32_t>(num(0, 0));
      const int user = move_user(move);
      mon::MoveInfo mi;
      const bool known = mons_ && mons_->move(mons_->move_by_hash(move), &mi);
      smashed_with_ = move;
      std::snprintf(buf, sizeof buf, "%s used %s!", user >= 0 ? mon_name(gs.party.mons[user]) : "\\PN", known ? mi.name : "it");
      return say(buf, 1);
    }
    case Native::PbEncounter: {
      // pbEncounter(:RockSmash) and friends.
      const uint32_t t = static_cast<uint32_t>(num(0, 0));
      const EncounterContext c = encounter_context();
      const int type = t == symbol_hash("RockSmash") ? kEncRockSmash : t == symbol_hash("OldRod") ? kEncOldRod
                     : t == symbol_hash("GoodRod") ? kEncGoodRod : t == symbol_hash("SuperRod") ? kEncSuperRod : -1;
      WildEncounter e;
      if (type < 0 || !encounters_.choose(type, c, &e)) return true;  // false
      add_second_wild(type, c, &e);
      const BattleRequest r = wild_request(e);
      rules_ = r.rules;
      return request_battle(in, r, ret);
    }
    case Native::RockSmashItem: {
      // rockSmashItem (New HMs.rb), without its fossil hats.
      static const char* const kBasic[] = {"ROCKGEM", "GROUNDGEM", "STEELGEM", "HARDSTONE", "HARDSTONE", "HARDSTONE",
                                           "ROCKGEM", "SMOOTHROCK", "STARDUST", "HEARTSCALE", "HEARTSCALE", "HEARTSCALE",
                                           "SOFTSAND", "HEARTSCALE", "RAREBONE"};
      static const char* const kRare[] = {"RAREBONE", "STARDUST", "ETHER", "REVIVE", "NUGGET", "DIAMOND"};
      static const char* const kFossils[] = {"ROOTFOSSIL", "CLAWFOSSIL", "DOMEFOSSIL", "HELIXFOSSIL",
                                             "SKULLFOSSIL", "ARMORFOSSIL", "JAWFOSSIL", "SAILFOSSIL"};
      if (random(100) >= 50) return true;
      const int basic = arg(0).truthy() ? 30 : 15, rare = arg(0).truthy() ? 6 : 0, fossils = gs.switch_on(12) ? 8 : 0;
      const int i = random(basic + rare + fossils);
      const char* item = i < basic ? kBasic[i % 15] : i < basic + rare ? kRare[i - basic] : kFossils[i - basic - rare];
      const Value v = Value::of_int(static_cast<int32_t>(symbol_hash(item)));
      return call_native(Native::PbItemBall, in, &v, 1, ret);
    }
    case Native::PickOne: {
      // pickOne([:A, :B]): one symbol of a list ("A,B").
      const char* list = arg(0).kind == Value::Str ? arg(0).s : "";
      int count = *list ? 1 : 0;
      for (const char* p = list; *p; ++p) count += *p == ',';
      int k = random(count);
      char name[40];
      int n = 0;
      for (const char* p = list; *p && k >= 0; ++p) {
        if (*p == ',') --k;
        else if (k == 0 && n < 39) name[n++] = *p;
      }
      name[n] = 0;
      *ret = Value::of_int(static_cast<int32_t>(symbol_hash(name)));
      return true;
    }
    case Native::TurnPlayerTowardsEvent: {
      int slot, ev;
      if (resolve_target(num(0, 0), map_id, event_id, &slot, &ev) != 0) return true;
      const EventState& e = slots_[slot].ev[ev];
      if (e.x != player_.x) player_.dir = e.x > player_.x ? kRight : kLeft;
      else if (e.y != player_.y) player_.dir = e.y > player_.y ? kDown : kUp;
      return true;
    }
    case Native::GamePlayerTurnGeneric:
      if (num(0, 0) == kDown || num(0, 0) == kLeft || num(0, 0) == kRight || num(0, 0) == kUp) player_.dir = num(0, 0);
      return true;
    case Native::EventX: case Native::EventY: {
      const bool self = arg(0).kind == Value::Int && num(0, 0) == event_id;
      *ret = Value::of_int(character_value(self ? kCharThis : num(0, 0), id == Native::EventX ? kCharX : kCharY, map_id, event_id));
      return true;
    }
    case Native::GameMapMapId: *ret = Value::of_int(current_map()); return true;
    case Native::DateString: {
      // 0: "2026.12.21"; 1: strftime("%I:%M %p").
      static char text[16];
      if (num(0, 0) == 1) {
        const int hour = gs.hour % 12 ? gs.hour % 12 : 12;
        std::snprintf(text, sizeof text, "%02d:%02d %s", hour, static_cast<int>(gs.unix_time / 60 % 60), gs.hour < 12 ? "AM" : "PM");
      } else {
        int y = 1970;
        int64_t d = gs.unix_time / 86400;
        auto leap = [](int v) { return v % 4 == 0 && (v % 100 != 0 || v % 400 == 0); };
        for (; d >= (leap(y) ? 366 : 365); ++y) d -= leap(y) ? 366 : 365;
        static const int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        int m = 0;
        for (int len; m < 11 && d >= (len = kDays[m] + (m == 1 && leap(y))); ++m) d -= len;
        std::snprintf(text, sizeof text, "%d.%d.%d", y % 10000, m + 1, static_cast<int>(d % 31) + 1);
      }
      *ret = Value::of_str(text);
      return true;
    }
    case Native::SetRocketPassword: {
      // "Species's Ability", kept in a variable.
      if (!mons_) return true;
      mon::BaseSpecies s;
      while (!mons_->species(static_cast<uint16_t>(1 + random(151)), &s)) {}
      std::snprintf(buf, sizeof buf, "%s's %s", s.name, mons_->ability_name(static_cast<uint16_t>(random(mons_->ability_total()))));
      buf[32] = 0;
      gs.set_variable_str(num(0, 0), buf);
      return true;
    }
    case Native::PbHealAll:
      heal_party();
      *ret = Value::of_bool(true);
      return true;
    // Battles: the app runs them (take_battle_request / finish_battle).
    case Native::PbTrainerBattle: {
      // pbTrainerBattle(type, name, endSpeech, double, partyID, canLose, outcomeVar)
      BattleRequest r;
      r.kind = BattleRequest::Kind::Trainer;
      r.trainer_type = static_cast<uint32_t>(num(0, 0));
      std::snprintf(r.trainer_name, sizeof r.trainer_name, "%s", arg(1).kind == Value::Str ? arg(1).s : "");
      if (arg(2).kind == Value::Str) std::snprintf(r.end_speech, sizeof r.end_speech, "%s", arg(2).s);
      if (arg(3).truthy()) rules_.set_size("double");
      r.version = num(4, 0);
      r.can_lose = arg(5).truthy();
      r.outcome_var = num(6, 1);
      return trainer_battle(in, r, ret);
    }
    case Native::PbWildBattle: case Native::PbWildBattleID: case Native::PbDoubleWildBattle: {
      // pbWildBattle(species, level, outcomeVar, canRun, canLose); the double
      // version takes two species/level pairs first, and a third at the end
      // makes it pbTripleWildBattle.
      const bool pair = id == Native::PbDoubleWildBattle;
      const int o = pair ? 4 : 2;
      BattleRequest r;
      for (int i = 0; pair && i < 2; ++i) {
        const int at = i ? 7 : 2;
        if (at >= argc) break;
        r.more[i] = randomizer_.static_encounter(species_from_value(arg(at)));
        r.more_level[i] = num(at + 1, 5);
      }
      if (pair) rules_.set_size(argc > 7 ? "triple" : "double");
      r.kind = BattleRequest::Kind::Wild;
      r.species = randomizer_.static_encounter(species_from_value(arg(0)));
      r.level = num(1, 5);
      r.outcome_var = num(o, 1);
      r.can_run = o + 1 >= argc || arg(o + 1).truthy();
      r.can_lose = arg(o + 2).truthy();
      if (r.species == 0) {
        rules_ = BattleRules{};
        set_status("wild battle: species not in this build");
        *ret = Value::of_bool(true);
        return true;
      }
      return request_battle(in, r, ret);
    }
    case Native::TripleWildBattle: {
      // pb1v3WildBattle: Mt. Silver's three.
      BattleRequest r;
      rules_.set_size(gs.partner.type ? "2v3" : "1v3");
      r.kind = BattleRequest::Kind::Wild;
      r.species = species_from_value(arg(0));
      r.level = num(1, 5);
      for (int i = 0; i < 2; ++i) {
        r.more[i] = species_from_value(arg(2 + 2 * i));
        r.more_level[i] = num(3 + 2 * i, 5);
      }
      r.outcome_var = num(6, 1);
      r.can_run = argc < 8 || arg(7).truthy();
      r.can_lose = arg(8).truthy();
      r.no_balls = true;
      if (!r.species) {
        rules_ = BattleRules{};
        set_status("wild battle: species not in this build");
        *ret = Value::of_bool(true);
        return true;
      }
      return request_battle(in, r, ret);
    }
    case Native::PbDoubleTrainerBattle: {
      // (type1, name1, version1, speech1, type2, name2, version2, speech2,
      // canLose, outcomeVar)
      rules_.set_size("double");
      auto text = [&](int i) { return arg(i).kind == Value::Str ? arg(i).s : ""; };
      BattleRequest r;
      r.kind = BattleRequest::Kind::Trainer;
      r.trainer_type = static_cast<uint32_t>(num(0, 0));
      r.version = num(2, 0);
      std::snprintf(r.trainer_name, sizeof r.trainer_name, "%s", text(1));
      std::snprintf(r.end_speech, sizeof r.end_speech, "%s", text(3));
      r.second_type = static_cast<uint32_t>(num(4, 0));
      r.second_version = num(6, 0);
      std::snprintf(r.second_name, sizeof r.second_name, "%s", text(5));
      std::snprintf(r.second_speech, sizeof r.second_speech, "%s", text(7));
      r.can_lose = arg(8).truthy();
      r.outcome_var = num(9, 1);
      return request_battle(in, r, ret);
    }
    case Native::PbPokemonMart: case Native::PointsMart: {
      // pbPokemonMart(stock, speech = nil, cantsell = false). The exporter
      // passes the stock array as "ITEM,ITEM,..." (D-053).
      if (mart_pending_) return true;
      mart_req_ = MartRequest{};
      if (arg(0).kind == Value::Str) {
        const char* s = arg(0).s;
        while (*s && mart_req_.count < MartRequest::kMaxStock) {
          char name[40];
          int n = 0;
          while (*s && *s != ',') {
            if (n < static_cast<int>(sizeof name) - 1) name[n++] = *s;
            ++s;
          }
          name[n] = 0;
          if (*s == ',') ++s;
          if (n > 0)
            mart_req_.stock[mart_req_.count++] =
                id == Native::PbPokemonMart ? randomizer_.item(symbol_hash(name), Randomizer::Source::Shop) : symbol_hash(name);
        }
      }
      if (arg(1).kind == Value::Str) {
        char speech[96];
        expand_message(arg(1).s, speech, sizeof speech, gs);
        std::snprintf(mart_req_.speech, sizeof mart_req_.speech, "%s", speech);
      }
      mart_req_.cant_sell = argc > 2 && arg(2).kind == Value::Bool && arg(2).i != 0;
      if (id == Native::PointsMart) {
        // pbVariablePokemonMart(stock, variable): paid for in points. The shop
        // spends "money", so the points stand in for it until it closes.
        points_var_ = num(1, 0);
        purse_ = gs.money;
        gs.money = gs.variable(points_var_);
        mart_req_.speech[0] = 0;
        mart_req_.points = mart_req_.cant_sell = true;
      }
      mart_pending_ = true;
      mart_taken_ = false;
      mart_owner_ = &in;
      in.await_message(Interpreter::Await::Fixed, 0);
      return false;
    }
    case Native::EnterPokemart: case Native::ExitPokemart: {
      // IF's shared Poké Mart interior (PokeMart.rb): map 357 at
      // POKEMART_DOOR_POS, back to the city's door on the way out. The
      // numerical ids are get_city_numerical_id's.
      constexpr int kVarCurrentMart = 291, kVarCityNumericalId = 14;
      constexpr int kMartMap = 357, kMartX = 12, kMartY = 12;
      static const struct { uint32_t city; int16_t number, map, x, y; } kDoors[] = {
          {symbol_hash("PEWTER"), 1, 380, 43, 24},
          {symbol_hash("CERULEAN"), 2, 1, 24, 22},
          {symbol_hash("VERMILLION"), 3, 19, 32, 13},
          {symbol_hash("LAVENDER"), 4, 50, 20, 23},
          {symbol_hash("CELADON"), 5, 95, 18, 15},
          {symbol_hash("FUCHSIA"), 6, 472, 7, 17},
          {symbol_hash("SAFFRON"), 7, 108, 53, 24},
          {symbol_hash("CINNABAR"), 8, 98, 30, 30},
          {symbol_hash("CRIMSON"), 22, 167, 21, 36},
          {symbol_hash("GOLDENROD"), 12, 237, 36, 33},
          {symbol_hash("AZALEA"), 11, 278, 34, 17},
          {symbol_hash("AZALEA_FLOODED"), 0, 338, 34, 17},
          {symbol_hash("VIOLET"), 10, 230, 20, 31},
          {symbol_hash("BLACKTHORN"), 15, 329, 16, 36},
          {symbol_hash("MAHOGANY"), 14, 631, 19, 19},
          {symbol_hash("ECRUTEAK"), 13, 359, 46, 38},
          {symbol_hash("OLIVINE"), 16, 138, 33, 23},
      };
      const uint32_t city = static_cast<uint32_t>(id == Native::EnterPokemart ? num(0, 0) : gs.variable(kVarCurrentMart));
      int door = 0;
      for (int i = 0; i < static_cast<int>(sizeof kDoors / sizeof *kDoors); ++i)
        if (kDoors[i].city == city) door = i;
      if (id == Native::EnterPokemart) {
        gs.set_variable(kVarCurrentMart, num(0, 0));
        gs.set_variable(kVarCityNumericalId, kDoors[door].city == city ? kDoors[door].number : 0);
        transfer(kMartMap, kMartX, kMartY, 0);
      } else {
        gs.set_variable(kVarCityNumericalId, 0);
        gs.set_variable(kVarCurrentMart, 0);
        transfer(kDoors[door].map, kDoors[door].x, kDoors[door].y, kDown);
      }
      return true;
    }
    case Native::PbPokeCenterPC:
    case Native::PbTrainerPC: {  // the one in the player's room
      // "\PN booted up the PC.", then the PC's own screen (screens/pc.h). The
      // script waits for finish_pc.
      if (pc_pending_) return true;
      show_message("\\se[PC open]\\PN booted up the PC.", false);
      pc_own_ = id == Native::PbTrainerPC;
      msg_owner_ = nullptr;  // closing it opens the PC; finish_pc resumes the script
      pc_pending_ = true;
      pc_taken_ = false;
      pc_owner_ = &in;
      in.await_message(Interpreter::Await::Fixed, 0);
      return false;
    }
    case Native::PokemonSelectionChoose: {
      // PokemonSelection.choose(min = 1, max = 6, canCancel = false, acceptFainted = false):
      // true once a team is chosen. rules() ignores acceptFainted, so
      // fainted Pokémon can never be picked.
      if (sel_pending_) return true;
      if (gs.selection_active) restore_selection();  // "Can't choose a new party until restore the old one"
      sel_req_ = SelectionRequest{};
      sel_var_ = 0;
      sel_req_.allowed = allowed_slots(argc > 4 ? arg(4) : Value::of_int(0));
      sel_req_.min = num(0, 1);
      sel_req_.max = num(1, 6);
      sel_req_.can_cancel = arg(2).truthy();
      if (sel_req_.min < 1) sel_req_.min = 1;
      if (sel_req_.max > mon::kPartySize) sel_req_.max = mon::kPartySize;
      sel_pending_ = true;
      sel_taken_ = false;
      sel_owner_ = &in;
      in.await_message(Interpreter::Await::YesNo);
      return false;
    }
    case Native::PokemonSelectionRestore:
      *ret = Value::of_bool(gs.on_trip() ? gs.return_party() : restore_selection());
      return true;
    case Native::SetGymType: case Native::SetGymTypeName: {
      // setGymTypeName(dst_var, gym_var, "NORMAL,ROCK,..."): the exporter's
      // stand-in for the gym scripts' GYM_TYPES_ARRAY lookup.
      const int gym = gs.variable(num(1, 0));
      const char* list = arg(2).kind == Value::Str ? arg(2).s : "";
      char sym[32] = {};
      int k = 0;
      for (const char* p = list; *p && k <= gym; ++p) {
        if (*p == ',') {
          ++k;
          continue;
        }
        const int len = static_cast<int>(std::strlen(sym));
        if (k == gym && len < 31) sym[len] = *p;
      }
      uint32_t type = randomizer_.gym_type(gym);
      if (!type) type = symbol_hash(sym);
      if (id == Native::SetGymType) {  // the symbol itself
        gs.set_variable(num(0, 0), static_cast<int32_t>(type));
        return true;
      }
      const char* name = sym;
      if (mons_)
        for (int t = 0; t < mons_->type_total(); ++t)
          if (mons_->type_hash(static_cast<uint8_t>(t)) == type) {
            name = mons_->type_name(static_cast<uint8_t>(t));
            break;
          }
      gs.set_variable_str(num(0, 0), name);
      return true;
    }
    case Native::PbShowMap:
      if (game_pending_ || !scripts_ || !scripts_->town_map().count()) return true;
      game_req_ = GameRequest{};
      game_req_.kind = GameRequest::Kind::TownMap;
      game_pending_ = true;
      game_taken_ = false;
      game_owner_ = &in;
      in.await_message(Interpreter::Await::Fixed, 0);
      return false;
    case Native::PbSetPokemonCenter:
      gs.center_map = current_map();
      gs.center_x = player_.x;
      gs.center_y = player_.y;
      gs.center_dir = player_.dir;
      if (gs.autosave_on() && gs.variable(GameState::kVarAutosaveHealing) == 0) gs.autosave_due = true;
      *ret = Value::of_bool(true);
      return true;
    case Native::PbTrainerIntro: case Native::PbTrainerEnd:
    case Native::PbTrainerName:
      *ret = Value::of_bool(true);
      return true;
    case Native::PbCut:  // the exporter spells it out (rewrites.inc)
    case Native::PbPokerusP: case Native::PbMoveTutorChoose:
    case Native::PbInSafariP: *ret = Value::of_bool(in_safari()); return true;
    case Native::PbOnBatteryP:
      return true;  // false

    case Native::PbToneChangeAll:
      start_tone(num(0, 0), num(1, 0), num(2, 0), num(3, 0), num(4, 0) * 3 / 2);
      return true;

    case Native::VBetweenP:
      *ret = Value::of_bool(arg(0).kind != Value::Str && num(0, 0) >= num(1, 0) && num(0, 0) <= num(2, 0));
      return true;

    // The randomizer: a new seed is a new shuffle.
    case Native::PbShuffleDex: case Native::InitRandomTypeArray: case Native::PbShuffleTrainers:
    case Native::PbShuffleTrainersCustom: case Native::PbShuffleItems: case Native::PbShuffleTMs: {
      const Modes::Seed kind = id == Native::PbShuffleDex          ? Modes::kWild
                               : id == Native::InitRandomTypeArray ? Modes::kGymTypes
                               : id == Native::PbShuffleItems      ? Modes::kItems
                               : id == Native::PbShuffleTMs        ? Modes::kTms
                                                                   : Modes::kTrainers;
      gs.modes.seed[kind] = gs.mon_rng.next();
      gs.touch();
      return true;
    }
    case Native::SumRandomOptions: {
      static char text[GameState::kTextLen];  // the script reads it later
      randomizer_.summary(text, sizeof text);
      *ret = Value::of_str(text);
      return true;
    }
    case Native::UnlockNewGamePlus: gs.new_game_plus = true; return true;

    // No effect on the console.
    case Native::PbAcceptNewQuest: case Native::FinishQuest:  // rewritten (rewrites.inc)
    case Native::PbDisplayText: case Native::PbClearText: case Native::PbDisplayNumber: case Native::PbClearNumber:
    case Native::ChangeOricorioFlower: case Native::Echoln:
    case Native::RefreshPlayerOutfit: case Native::PokemonGlobalNextBattleBackSet:
    case Native::PbCaveEntranceEx:  // the transfer fades by itself
    case Native::PokemonStorageUnlockBox: case Native::AddPokemonStorageTransferBox:
    case Native::PbSynchronizeQuestLog: return true;
    case Native::FailAllIncompleteRocketQuests: {
      bool any = false;
      for (int i = 0; i < gs.quest_count; ++i) {
        ScriptData::QuestInfo info;
        if (gs.quests[i].done || !scripts_ || !scripts_->quest_info(gs.quests[i].id, &info) ||
            info.kind != ScriptData::kRocketQuest)
          continue;
        finish_rocket_quest(gs.quests[i].id);
        any = true;
      }
      return any ? say("\\me[Voltorb Flip Game Over]\\C[2]Mission Failed...", 0) : true;
    }

    // The S.S. Anne waiter job (rewrites.inc): lists are "a|b|c", dishes digits.
    case Native::ListItem: {
      static char item[96];
      const char* p = arg(0).kind == Value::Str ? arg(0).s : "";
      for (int skip = num(1, 0); skip > 0 && *p; ++p) skip -= *p == '|';
      size_t n = 0;
      for (; *p && *p != '|' && n + 1 < sizeof item; ++p) item[n++] = *p;
      item[n] = 0;
      *ret = Value::of_str(item);
      return true;
    }
    case Native::HeldDishCount:
      *ret = Value::of_int(arg(0).kind == Value::Str ? static_cast<int32_t>(std::strlen(arg(0).s)) : 0);
      return true;
    case Native::HeldDish: {
      const int n = arg(0).kind == Value::Str ? static_cast<int>(std::strlen(arg(0).s)) : 0, i = num(1, -1);
      *ret = Value::of_int(i >= 0 && i < n ? arg(0).s[i] - '0' : -1);
      return true;
    }
    case Native::HeldDishAdd: case Native::HeldDishSwap: case Native::HeldDishDrop: {
      static char held[8];
      char next[8];
      std::snprintf(next, sizeof next, "%.6s", arg(0).kind == Value::Str ? arg(0).s : "");
      const size_t n = std::strlen(next);
      const int v = num(1, 0);
      if (id == Native::HeldDishAdd) {
        next[n] = static_cast<char>('0' + v);
        next[n + 1] = 0;
      } else if (id == Native::HeldDishSwap) {
        if (n) next[0] = static_cast<char>('0' + v);
      } else if (v >= 0 && v < static_cast<int>(n)) {
        std::memmove(next + v, next + v + 1, n - static_cast<size_t>(v));
      }
      std::memcpy(held, next, sizeof held);
      *ret = Value::of_str(held);
      return true;
    }
    case Native::HeldDishNames: case Native::ChooseHeldDish: {
      static char names[GameState::kTextLen];
      const char* held = arg(1).kind == Value::Str ? arg(1).s : "";
      char items[7][64];
      const char* ptr[7];
      int n = 0;
      for (; held[n] && n < 6; ++n) {
        const char* p = arg(0).kind == Value::Str ? arg(0).s : "";
        for (int skip = held[n] - '0'; skip > 0 && *p; ++p) skip -= *p == '|';
        std::snprintf(items[n], sizeof items[n], "%.*s", static_cast<int>(std::strcspn(p, "|")), p);
        ptr[n] = items[n];
      }
      if (id == Native::HeldDishNames) {
        size_t at = 0;
        names[0] = 0;
        for (int i = 0; i < n && at < sizeof names; ++i)
          at += static_cast<size_t>(std::snprintf(names + at, sizeof names - at, "%s%s", i ? "\n- " : "", items[i]));
        *ret = Value::of_str(names);
        return true;
      }
      ptr[n] = "Cancel";
      show_choices(ptr, n + 1, n);
      msg_owner_ = &in;
      in.await_message(Interpreter::Await::Choice);
      return false;
    }
    case Native::PickSome: {
      // Array#sample over "A,B,C": that many different ones, "B,A".
      static char out[GameState::kTextLen];
      char list[400];
      std::snprintf(list, sizeof list, "%s", arg(0).kind == Value::Str ? arg(0).s : "");
      const char* items[32];
      int n = 0;
      for (char* p = list; *p && n < 32;) {
        items[n++] = p;
        p += std::strcspn(p, ",");
        if (*p) *p++ = 0;
      }
      size_t at = 0;
      out[0] = 0;
      for (int k = num(1, 1); k > 0 && n > 0 && at < sizeof out; --k) {
        const int i = random(n);
        at += static_cast<size_t>(std::snprintf(out + at, sizeof out - at, "%s%s", at ? "," : "", items[i]));
        items[i] = items[--n];
      }
      *ret = Value::of_str(out);
      return true;
    }

    // Day Care. -1 stands for "the one that is there".
    case Native::PbDayCareDeposited:
      *ret = Value::of_int(gs.daycare[0].mon.exists() + gs.daycare[1].mon.exists());
      return true;
    case Native::PbDayCareGetDeposited: case Native::PbDayCareGetLevelGain: {
      int i = num(0, 0);
      if (i < 0) i = gs.daycare[0].mon.exists() ? 0 : 1;
      if (i > 1 || !gs.daycare[i].mon.exists()) return true;
      const GameState::DayCareSlot& slot = gs.daycare[i];
      const int gain = slot.mon.level - slot.start_level;
      if (num(1, -1) >= 0) gs.set_variable_str(num(1, 0), mon_name(slot.mon));
      if (num(2, -1) >= 0) gs.set_variable(num(2, 0), id == Native::PbDayCareGetLevelGain ? gain : (gain + 1) * 100);
      *ret = Value::of_bool(true);
      return true;
    }
    case Native::PbDayCareGetCompatibility: 
      gs.set_variable(num(0, 0), mons_ && gs.daycare[0].mon.exists() && gs.daycare[1].mon.exists()
                                     ? mon::breeding_compat(*mons_, gs.daycare[0].mon, gs.daycare[1].mon) : 0);
      return true;
    case Native::PbEggGeneratedP:
      *ret = Value::of_bool(gs.daycare_egg && gs.daycare[0].mon.exists() && gs.daycare[1].mon.exists());
      return true;
    case Native::PbDayCareDeposit: {
      const int i = num(0, -1);
      GameState::DayCareSlot& slot = gs.daycare[gs.daycare[0].mon.exists() ? 1 : 0];
      if (i < 0 || i >= gs.party.count || slot.mon.exists()) return true;
      gs.daycare_egg = false;
      gs.daycare_steps = 0;
      slot.mon = gs.party.mons[i];
      slot.start_level = slot.mon.level;
      gs.party.remove(i);
      if (slot.mon.hp > 0 || !gs.challenge.no_reviving) slot.mon.hp = slot.mon.stats[mon::kHp];
      slot.mon.status = mon::Status::None;
      slot.mon.status_count = 0;
      for (int m = 0; m < mon::kMaxMoves; ++m) {
        mon::MoveInfo mi;
        if (slot.mon.moves[m] != mon::kNone16 && mons_ && mons_->move(slot.mon.moves[m], &mi))
          slot.mon.pp[m] = static_cast<uint8_t>(mi.pp + mi.pp * slot.mon.pp_ups[m] / 5);
      }
      gs.touch();
      return true;
    }
    case Native::PbDayCareWithdraw: {
      const int i = num(0, -1);
      if (i < 0 || i > 1 || !gs.daycare[i].mon.exists()) return true;
      const int where = gs.store_pokemon(gs.daycare[i].mon);
      if (where == -2) return say("There's no room in the party or the PC.", 0);
      std::snprintf(buf, sizeof buf, "%s was sent to the PC.", mon_name(gs.daycare[i].mon));
      gs.daycare[i] = GameState::DayCareSlot{};
      gs.daycare_egg = false;
      gs.touch();
      return where >= 0 ? say(buf, 0) : true;
    }
    case Native::DayCareChoose: {
      if (!gs.daycare[0].mon.exists() || !gs.daycare[1].mon.exists()) {
        *ret = Value::of_int(gs.daycare[0].mon.exists() ? 0 : 1);
        return true;
      }
      char items[2][64];
      for (int i = 0; i < 2; ++i)
        std::snprintf(items[i], sizeof items[i], "%s (Lv.%d)", mon_name(gs.daycare[i].mon), gs.daycare[i].mon.level);
      const char* ptr[3] = {items[0], items[1], "Cancel"};
      show_message(arg(0).kind == Value::Str ? arg(0).s : "", true);
      show_choices(ptr, 3, 2);
      msg_owner_ = &in;
      in.await_message(Interpreter::Await::Choice);
      return false;
    }
    case Native::PbCheckAble: {
      // Is there an able Pokémon besides this one?
      bool other = false;
      for (int i = 0; i < gs.party.count; ++i) other |= i != num(0, -1) && gs.party.mons[i].able();
      *ret = Value::of_bool(other);
      return true;
    }

    // Move Deleter.
    case Native::PartyMoveCount: case Native::ChooseMoveOf: case Native::MoveNameOf: case Native::ForgetMoveAt: {
      const int i = num(0, -1), at = num(1, -1);
      if (id == Native::MoveNameOf) *ret = Value::of_str("");
      if (i < 0 || i >= gs.party.count || !mons_) return true;
      mon::Pokemon& p = gs.party.mons[i];
      static char names[mon::kMaxMoves][32];
      const char* ptr[mon::kMaxMoves + 1];
      int n = 0;
      for (; n < mon::kMaxMoves && p.moves[n] != mon::kNone16; ++n) {
        mon::MoveInfo mi;
        std::snprintf(names[n], sizeof names[n], "%s", mons_->move(p.moves[n], &mi) ? mi.name : "");
        ptr[n] = names[n];
      }
      if (id == Native::PartyMoveCount) {
        *ret = Value::of_int(n);
      } else if (id == Native::MoveNameOf) {
        if (at >= 0 && at < n) *ret = Value::of_str(names[at]);
      } else if (id == Native::ForgetMoveAt) {
        if (at < 0 || at >= n || n < 2) return true;
        mon::add_learned_move(&p, p.moves[at]);
        for (int m = at; m < mon::kMaxMoves; ++m) {
          const bool last = m + 1 == mon::kMaxMoves;
          p.moves[m] = last ? mon::kNone16 : p.moves[m + 1];
          p.pp[m] = last ? 0 : p.pp[m + 1];
          p.pp_ups[m] = last ? 0 : p.pp_ups[m + 1];
        }
        gs.touch();
      } else {
        ptr[n] = "Cancel";
        show_choices(ptr, n + 1, n);
        msg_owner_ = &in;
        in.await_message(Interpreter::Await::Choice);
        return false;
      }
      return true;
    }

    // Vermilion's Magikarp contest.
    case Native::PokemonWeight: {
      const int i = num(0, -1);
      *ret = Value::of_int(i >= 0 && i < gs.party.count ? contest_weight(gs.party.mons[i], 0) : 0);
      return true;
    }
    case Native::GenerateWeightContestEntries:
      gs.set_variable(num(2, 4), contest_entry(species_from_value(arg(0)), num(1, 5), num(3, 0)));
      return true;
    case Native::WeightContestRecord: {
      // (species, level, nerf, entries, record variable, names variable,
      // holder variable); entries -1: one for each hour since 6 o'clock.
      const int record = num(4, 0);
      int entries = num(3, 0);
      if (entries < 0) {
        if (gs.hour < 6) gs.set_variable(record, 0);
        entries = gs.hour - 5;
      }
      for (; entries > 0; --entries) {
        const int w = contest_entry(species_from_value(arg(0)), num(1, 5), num(2, 0));
        gs.set_variable(4, w);
        if (w <= gs.variable(record)) continue;
        gs.set_variable(record, w);
        const char* names = num(5, 0) > 0 ? gs.variable_str(num(5, 0)) : nullptr;
        if (!names) continue;
        int count = 1;
        for (const char* p = names; *p; ++p) count += *p == ',';
        const char* p = names;
        for (int skip = random(count); skip > 0; ++p) skip -= *p == ',';
        char name[32];
        std::snprintf(name, sizeof name, "%.*s", static_cast<int>(std::strcspn(p, ",")), p);
        gs.set_variable_str(num(6, 0), name);
      }
      return true;
    }

    case Native::PathFindingGetDirection:
      *ret = Value::of_int(path_direction(num(0, 0), num(1, 0), num(2, kLeft)));
      return true;
    case Native::IsPlayerMale: *ret = Value::of_bool(gs.variable(52) == 1); return true;

    // pbRegisterPartner(type, name, version): they fight along until
    // pbDeregisterPartner. The app makes their party for the first battle.
    case Native::PbRegisterPartner:
      gs.partner = GameState::Partner{};
      gs.partner.type = static_cast<uint32_t>(num(0, 0));
      std::snprintf(gs.partner.name, sizeof gs.partner.name, "%s", arg(1).kind == Value::Str ? arg(1).s : "");
      gs.partner.version = num(2, 0);
      gs.bicycle = pass_.bicycle = false;  // pbCancelVehicles
      gs.touch();
      *ret = Value::of_int(0);
      return true;
    case Native::PbDeregisterPartner: case Native::PbRemoveDependencies:
      if (id == Native::PbRemoveDependencies) remove_followers(true);
      gs.partner = GameState::Partner{};
      *ret = Value::of_int(0);
      return true;
    case Native::SetBattleRule:
      battle_rule(a, argc);
      *ret = Value::of_int(0);
      return true;

    // pbAddDependency2(event, name, common event): they walk behind the player.
    case Native::PbAddDependency2:
      add_follower(num(0, 0) > 0 ? num(0, 0) : event_id, arg(1).kind == Value::Str ? symbol_hash(arg(1).s) : 0, num(2, 0));
      *ret = Value::of_int(0);
      return true;
    case Native::PbRemoveDependency2:
      remove_follower(find_follower(arg(0).kind == Value::Str ? symbol_hash(arg(0).s) : 0));
      *ret = Value::of_int(0);
      return true;
    // Where a follower stands; without one, the tile left of the player.
    case Native::FollowerX: case Native::FollowerY: {
      const int i = find_follower(arg(0).kind == Value::Str ? symbol_hash(arg(0).s) : 0);
      if (id == Native::FollowerX) *ret = Value::of_int(i >= 0 ? walks_[i].x : player_.x - 1);
      else *ret = Value::of_int(i >= 0 ? walks_[i].y : player_.y);
      return true;
    }

    case Native::PbAddQuest: case Native::GiveJigglypuffScribbles:
    case Native::PbGlobalLock: case Native::PbGlobalUnlock:
    case Native::FixRivalStarter:  // setRivalStarter has always run in this build
    // The starter in a window above the question that follows; the game shows it
    // with a message of its own first.
    case Native::ShowStarter: {
      mon::Species s;
      if (const uint32_t sp = species_from_value(arg(0)); sp && mon::compose_id(*mons_, sp, &s)) {
        art_body_ = s.body;
        art_head_ = s.head;
        art_serial_ = msg_.serial + 1;
        art_texts_ = 2;  // the question, then its answers
      }
      *ret = Value::of_int(0);
      return true;
    }
    case Native::SetDialogIconOff: case Native::SetDialogIconOn: case Native::SetStarterEasterEgg:
      *ret = Value::of_int(0);
      return true;

    case Native::GotFusedPokemonAsStarter: *ret = Value::of_bool(false); return true;

    // Control Timer and its condition (30 fps-independent: in 60ths).
    case Native::ControlTimer: timer_ = num(0, 0) == 0 ? num(1, 0) * 60 : -1; return true;
    case Native::TimerTest:
      *ret = Value::of_bool(timer_ >= 0 && (num(1, 0) == 0 ? timer_ / 60 >= num(0, 0) : timer_ / 60 <= num(0, 0)));
      return true;

    // Move tutors (pbMoveTutorChoose in three steps, rewrites.inc).
    case Native::TutorPokemon: {
      if (sel_pending_ || !mons_) return true;
      const uint16_t move = mons_->move_by_hash(static_cast<uint32_t>(num(0, 0)));
      tutor_slot_ = -1;
      sel_req_ = SelectionRequest{};
      sel_req_.min = sel_req_.max = 1;
      sel_req_.can_cancel = sel_req_.fainted_ok = true;
      sel_req_.allowed = 0;
      for (int i = 0; i < gs.party.count; ++i)
        if (mon::can_teach(*mons_, gs.party.mons[i], move) == mon::TeachCheck::Ok)
          sel_req_.allowed |= static_cast<uint8_t>(1u << i);
      if (!sel_req_.allowed) return say("None of your Pok\xC3\xA9mon can learn this move.", 0);
      sel_var_ = -1;
      sel_pending_ = true;
      sel_taken_ = false;
      sel_owner_ = &in;
      in.await_message(Interpreter::Await::Fixed, 0);
      return false;
    }
    case Native::TutorMove: {
      // The slot the move goes to; kMaxMoves = given up.
      *ret = Value::of_int(mon::kMaxMoves);
      if (tutor_slot_ < 0 || tutor_slot_ >= gs.party.count || !mons_) return true;
      const mon::Pokemon& p = gs.party.mons[tutor_slot_];
      const int n = mon::move_count(p);
      if (n < mon::kMaxMoves) {
        *ret = Value::of_int(n);
        return true;
      }
      static char names[mon::kMaxMoves][32];
      const char* ptr[mon::kMaxMoves + 1];
      mon::MoveInfo mi;
      for (int i = 0; i < n; ++i) {
        std::snprintf(names[i], sizeof names[i], "%s", mons_->move(p.moves[i], &mi) ? mi.name : "");
        ptr[i] = names[i];
      }
      ptr[n] = "Cancel";
      const bool known = mons_->move(num(0, 0) ? mons_->move_by_hash(static_cast<uint32_t>(num(0, 0))) : relearn_move_, &mi);
      std::snprintf(buf, sizeof buf, "Please choose a move that will be replaced with %s.", known ? mi.name : "it");
      show_message(buf, true);
      show_choices(ptr, n + 1, n);
      msg_owner_ = &in;
      in.await_message(Interpreter::Await::Choice);
      return false;
    }
    case Native::TutorTeach: case Native::LearnMoveAt: {
      const bool tutor = id == Native::TutorTeach;
      const int who = tutor ? tutor_slot_ : num(0, -1);
      *ret = Value::of_bool(false);
      if (who < 0 || who >= gs.party.count || !mons_) return true;
      mon::Pokemon& p = gs.party.mons[who];
      const uint32_t hash = static_cast<uint32_t>(num(tutor ? 0 : 1, 0));
      const uint16_t move = tutor && !hash ? relearn_move_ : mons_->move_by_hash(hash);
      // Pokemon#learn_move drops the first move when all four are taken.
      const int slot = tutor ? num(1, mon::kMaxMoves) : mon::move_count(p) < mon::kMaxMoves ? mon::move_count(p) : 0;
      if (!mon::teach_move(*mons_, &p, move, slot)) return true;
      gs.touch();
      if (!tutor) return true;
      mon::MoveInfo mi;
      mons_->move(move, &mi);
      std::snprintf(buf, sizeof buf, "%s learned %s!", mon_name(p), mi.name);
      return say(buf, 1);
    }

    // Quests (QuestLogScript.rb). No quest log screen yet.
    case Native::QuestAccept: case Native::QuestFinish: case Native::QuestText: case Native::PbCompletedQuestP: {
      char key[16];
      std::snprintf(key, sizeof key, "%d", static_cast<int>(num(0, 0)));
      const uint32_t qid = arg(0).kind == Value::Str ? str_hash(arg(0)) : symbol_hash(key);
      ScriptData::QuestInfo info;
      if (scripts_) scripts_->quest_info(qid, &info);
      const bool main_quest = info.kind == ScriptData::kMainQuest, rocket = info.kind == ScriptData::kRocketQuest;
      GameState::Quest* q = gs.find_quest(qid);
      if (id == Native::PbCompletedQuestP) {
        *ret = Value::of_bool(q && q->done);
      } else if (id == Native::QuestText) {
        static char text[2][320];
        char* t = text[num(1, 0) & 1];
        if (num(1, 0) == 0) std::snprintf(t, sizeof text[0], "\\me[%s]\\C[%d]%s%s", rocket ? "rocketQuest" : "Voltorb Flip Win",
                                           main_quest ? 3 : rocket ? 2 : 6, main_quest ? "NEW MAIN OBJECTIVE: " : rocket ? "NEW MISSION: " : "NEW QUEST: ", info.name);
        else if (num(1, 0) == 1) std::snprintf(t, sizeof text[0], "\\C[%d]%s", rocket ? 2 : 1, info.description);
        else std::snprintf(t, sizeof text[0], "\\me[match_call]\\C[6]Quest completed!");
        *ret = Value::of_str(t);
      } else if (id == Native::QuestAccept) {
        *ret = Value::of_bool(!q && gs.quest_count < GameState::kQuests);
        if (q || gs.quest_count >= GameState::kQuests) return true;
        gs.quests[gs.quest_count++] = {qid, false};
        if (rocket) return true;  // addRocketQuest keeps no count
        gs.set_variable(96, gs.variable(96) + 1);  // accepted
        gs.set_variable(97, gs.variable(97) + 1);  // active
      } else {
        *ret = Value::of_bool(!(q && q->done));
        if (q && q->done) return true;
        // Accepted before saves kept quests: count it all the same.
        if (!q && gs.quest_count < GameState::kQuests) q = &(gs.quests[gs.quest_count++] = {qid, false});
        if (q) q->done = true;
        gs.set_variable(222, gs.variable(222) + 1);  // karma
        if (gs.variable(97) > 0) gs.set_variable(97, gs.variable(97) - 1);
        gs.set_variable(98, gs.variable(98) + 1);  // completed
      }
      return true;
    }
    case Native::QuestStat: {
      static char text[48];
      int done = 0;
      for (int i = 0; i < gs.quest_count; ++i) done += gs.quests[i].done;
      static const char* const kLabel[] = {"Accepted quests", "Completed quests", "In-progress"};
      const int k = num(0, 0) % 3, v = k == 0 ? gs.quest_count : k == 1 ? done : gs.quest_count - done;
      std::snprintf(text, sizeof text, "%s: \\C[1]%d", kLabel[k], v);
      *ret = Value::of_str(text);
      return true;
    }
    case Native::QuestRewardDue: case Native::QuestRewardItem: case Native::QuestRewardQuantity:
    case Native::QuestRewardGiven: case Native::QuestRewardNext: {
      // QUEST_REWARDS (QuestRewards.rb, Kanto).
      static const struct {
        uint8_t quests, quantity;
        const char* item;
        bool many;
      } kRewards[] = {{1, 1, "HM08", false},         {5, 1, "AMULETCOIN", false}, {10, 1, "LANTERN", false},
                      {15, 3, "LINKINGCORD", false}, {20, 1, "SLEEPINGBAG", false}, {30, 1, "MISTSTONE", true},
                      {50, 1, "GSBALL", false},      {60, 1, "MASTERBALL", true}};
      constexpr int kCount = static_cast<int>(sizeof kRewards / sizeof kRewards[0]);
      int done = 0;
      for (int i = 0; i < gs.quest_count; ++i) {
        ScriptData::QuestInfo info;
        if (scripts_) scripts_->quest_info(gs.quests[i].id, &info);
        done += gs.quests[i].done && info.kind != ScriptData::kMainQuest;
      }
      int next = 0;  // the first reward not handed out
      for (; next < kCount; ++next) {
        if (gs.quest_rewards >> next & 1) continue;
        if (done < kRewards[next].quests || kRewards[next].many ||
            gs.item_quantity(symbol_hash(kRewards[next].item)) == 0) break;
        gs.quest_rewards = static_cast<uint16_t>(gs.quest_rewards | 1u << next);  // already owns it
      }
      if (id == Native::QuestRewardNext) {
        static char text[96];
        const int left = next < kCount ? kRewards[next].quests - done : 0;
        if (left <= 0) std::snprintf(text, sizeof text, "I have no more rewards to give you! Thanks for helping all these people!");
        else std::snprintf(text, sizeof text, "Help %d more %s and I'll give you something good!", left, left == 1 ? "person" : "people");
        *ret = Value::of_str(text);
        return true;
      }
      const bool due = next < kCount && done >= kRewards[next].quests;
      if (id == Native::QuestRewardDue) *ret = Value::of_bool(due);
      else if (!due) return true;
      else if (id == Native::QuestRewardItem) *ret = Value::of_int(static_cast<int32_t>(symbol_hash(kRewards[next].item)));
      else if (id == Native::QuestRewardQuantity) *ret = Value::of_int(kRewards[next].quantity);
      else gs.quest_rewards = static_cast<uint16_t>(gs.quest_rewards | 1u << next);
      return true;
    }

    // Diglett's Cave.
    case Native::SetSelfSwitchRange:
      for (int ev = num(0, 0); ev <= num(1, -1) && ev - num(0, 0) < 256; ++ev)
        gs.set_self_switch(map_id, ev, arg(2).kind == Value::Str ? (arg(2).s[0] - 'A') & 3 : 0, arg(3).truthy());
      return true;
    // Self switches of another map (map, event, letter) / (map, first, last).
    case Native::MapSelfSwitch:
      *ret = Value::of_bool(gs.self_switch(num(0, 0), num(1, 0), arg(2).kind == Value::Str ? (arg(2).s[0] - 'A') & 3 : 0));
      return true;
    case Native::ClearSelfSwitches:
      for (int ev = num(1, 0); ev <= num(2, -1) && ev - num(1, 0) < 256; ++ev)
        for (int ch = 0; ch < 3; ++ch) gs.set_self_switch(num(0, 0), ev, ch, false);
      return true;
    case Native::NextDoll: {
      // The creepy house's dolls: an unused one of four events of map 714
      // appears. Variable 5 holds the used ones as bits (upstream: an array).
      static const int kDolls[4] = {14, 6, 12, 10};
      int used = arg(0).truthy() ? 0 : gs.variable(5) & 15;
      if (used == 15) return true;
      int i = static_cast<int>(gs.mon_rng.below(4));
      while (used >> i & 1) i = (i + 1) & 3;
      gs.set_variable(5, used | 1 << i);
      gs.set_self_switch(714, kDolls[i], 0, true);
      return true;
    }
    case Native::GroomPokemon: {  // Pokemon#changeHappiness("groom")
      const int i = num(0, -1);
      if (i < 0 || i >= gs.party.count) return true;
      mon::Pokemon& p = gs.party.mons[i];
      const int h = p.happiness + (p.happiness < 200 ? 10 : 4);
      p.happiness = static_cast<uint8_t>(h > 255 ? 255 : h);
      gs.touch();
      return true;
    }
    case Native::PartyKnowsMove: *ret = Value::of_bool(mon_with_move(static_cast<uint32_t>(num(0, 0))) >= 0); return true;
    case Native::SafariStart:
      gs.safari_map = map_id;
      gs.safari_balls = num(0, 30);
      gs.safari_steps = 600;  // Settings::SAFARI_STEPS
      gs.touch();
      return true;

    case Native::ScatterEvents:  // (first, last, x, width, y, height)
      for (int ev = num(0, 0); ev <= num(1, -1) && ev - num(0, 0) < 256; ++ev) {
        int x = 0, y = 0;
        for (int tries = 0; tries < 20; ++tries) {  // not onto the player
          x = num(2, 0) + gs.mon_rng.below(num(3, 1));
          y = num(4, 0) + gs.mon_rng.below(num(5, 1));
          if (x != player_.x || y != player_.y) break;
        }
        set_event_position(ev, 0, x, y, 0, map_id, event_id);
      }
      return true;
    case Native::GameMapPassableP: *ret = Value::of_bool(player_can_pass(num(0, 0), num(1, 0), num(2, 0))); return true;

    case Native::PbGetTimeNowMin: *ret = Value::of_int(gs.minute); return true;
    case Native::PbChooseItemFromList: case Native::ChooseFossil: {
      // pbChooseItemFromList(message, variable, items...): of those in the
      // Bag. The variable gets the item (0 = none or cancelled).
      // chooseFossil(variable): the lab's nine fossils, -1 = cancelled.
      static uint32_t offered[10];
      static int offered_n = 0;
      if (list_var_ >= 0) return true;
      const bool fossil = id == Native::ChooseFossil;
      const int var = num(fossil ? 0 : 1, 0), last = fossil ? kFossilCount : 7;
      const char* ptr[10];
      offered_n = 0;
      for (int i = 0; i < last; ++i) {
        const uint32_t item = fossil ? symbol_hash(kFossils[i][0]) : static_cast<uint32_t>(num(i + 2, 0));
        if (!item || gs.item_quantity(item) <= 0) continue;
        const char* name = scripts_ ? scripts_->item_name(item) : nullptr;
        ptr[offered_n] = name ? name : "???";
        offered[offered_n++] = item;
      }
      gs.set_variable(var, 0);
      if (!offered_n) return true;
      list_cancel_ = fossil ? -1 : 0;
      ptr[offered_n] = "Cancel";
      list_items_ = offered;
      list_n_ = offered_n;
      list_var_ = var;
      show_message(fossil ? "Do you have a fossil for us to revive?" : arg(0).kind == Value::Str ? arg(0).s : "", true);
      show_choices(ptr, offered_n + 1, offered_n);
      msg_owner_ = &in;
      in.await_message(Interpreter::Await::Choice);
      return false;
    }

    // Cinnabar Island.
    case Native::FossilSpecies: {  // pbConvertItemToPokemon
      *ret = Value::of_int(0);
      for (const auto& f : kFossils)
        if (symbol_hash(f[0]) == static_cast<uint32_t>(num(0, 0))) *ret = Value::of_int(mons_ ? mons_->species_by_hash(symbol_hash(f[1])) : 0);
      return true;
    }
    case Native::ItemName: {
      const char* name = scripts_ ? scripts_->item_name(static_cast<uint32_t>(num(0, 0))) : nullptr;
      *ret = Value::of_str(name ? name : "");
      return true;
    }
    case Native::NatureName: case Native::RandomNature: {
      const int slot = num(0, -1);
      const bool there = mons_ && slot >= 0 && slot < gs.party.count;
      if (id == Native::NatureName) {
        *ret = Value::of_str(there ? mons_->nature_name(gs.party.mons[slot].nature) : "");
      } else if (there) {
        mon::Pokemon& p = gs.party.mons[slot];
        mon::Species s;
        const int was_max = p.stats[mon::kHp];
        p.nature = static_cast<uint8_t>(gs.mon_rng.below(25));
        mon::compose_id(*mons_, p.species_id(mons_->nb_pokemon()), &s);
        mon::calc_stats(*mons_, s, &p);
        if (p.hp > 0) p.hp = static_cast<uint16_t>(p.hp + p.stats[mon::kHp] - was_max);
      }
      return true;
    }
    case Native::PbTransferSurfing:  // Transfer Player, still on the water
      if (!request_transfer(num(0, 0), num(1, 0), num(2, 0), num(3, 0), true)) return true;
      pending_surf_ = true;
      in.wait_transfer();
      return true;

    case Native::PbTransferUnderwater:  // the same underwater
      if (!request_transfer(num(0, 0), num(1, player_.x), num(2, player_.y), num(3, 0), true)) return true;
      pending_dive_ = true;
      in.wait_transfer();
      return true;

    // The Sealed Chamber (RegiPuzzles.rb). Its doors hold the Pokémon put in
    // variables 178 to 180.
    case Native::DoorPick: {  // the party slot about to go into a door
      const int slot = num(0, -1);
      door_pick_ = slot >= 0 && slot < gs.party.count ? gs.party.mons[slot] : mon::Pokemon{};
      return true;
    }
    case Native::DoorStore: case Native::DoorTake: case Native::DoorName: case Native::DoorHasTypeP: {
      const int k = num(0, -1) == 154 ? GameState::kEusineDoor : num(0, -1) - 178;
      *ret = Value::of_int(0);
      if (k < 0 || k >= GameState::kDoors) return true;
      mon::Pokemon& in_door = gs.door_mons[k];
      mon::Species s;
      if (id == Native::DoorStore) {
        in_door = door_pick_;
        door_pick_ = mon::Pokemon{};
        gs.touch();
      } else if (!in_door.exists() || !mons_) {
        return true;
      } else if (id == Native::DoorTake) {
        if (k == GameState::kEusineDoor) in_door.hp = 0;  // it has just been beaten
        if (gs.store_pokemon(in_door) == -2) return true;  // stays put while the PC is full
        in_door = mon::Pokemon{};
        gs.touch();
      } else if (id == Native::DoorName) {
        *ret = Value::of_str(mon_name(in_door));
      } else {
        const uint32_t type = static_cast<uint32_t>(num(1, 0));
        *ret = Value::of_bool(mon::compose(*mons_, in_door.body, in_door.head, &s) &&
                              (mons_->type_hash(s.type1) == type || mons_->type_hash(s.type2) == type));
      }
      return true;
    }
    case Native::BoulderLineP: {  // (x, y1, y2): an event stands on every tile
      const MapSlot* s = current();
      bool all = s != nullptr;
      for (int y = num(1, 0); all && y <= num(2, -1); ++y) {
        bool found = false;
        for (int i = 0; i < s->events.count() && !found; ++i) found = s->ev[i].page >= 0 && s->ev[i].x == num(0, -1) && s->ev[i].y == y;
        all = found;
      }
      *ret = Value::of_bool(all);
      return true;
    }
    case Native::BoulderStopsP: {  // a boulder on ice slides until something stops it
      int slot, ev;
      *ret = Value::of_bool(true);
      if (!find_event(map_id, event_id, &slot, &ev)) return true;
      const EventState& e = slots_[slot].ev[ev];
      const uint32_t ahead = slots_[slot].map.terrain_at(e.x + dir_dx(e.dir), e.y + dir_dy(e.dir), pass_);
      *ret = Value::of_bool(!event_can_move(slots_[slot], ev, e.dir) || !(ahead & kIce));
      return true;
    }
    case Native::RegiBoulder: {  // regirock_steel_move_boulder: floor switches under boulders
      static constexpr int8_t kFloorSwitch[][2] = {{16, 21}, {18, 21}, {20, 21}, {22, 21}, {16, 23},
                                                   {22, 23}, {16, 25}, {18, 25}, {20, 25}, {22, 25}};
      int slot, ev;
      if (!find_event(map_id, event_id, &slot, &ev)) return true;
      const auto press = [&](int x, int y, bool on) {
        for (const auto& at : kFloorSwitch) {
          if (at[0] != x || at[1] != y) continue;
          push_audio(AudioCmd{AudioCmd::Kind::Se, audio::sound_key(audio::Cat::Se, "Entering Door"), 80, 100, 0});
          for (int i = 0; i < slots_[slot].events.count(); ++i)
            if (i != ev && slots_[slot].ev[i].page >= 0 && slots_[slot].ev[i].x == x && slots_[slot].ev[i].y == y) {
              gs.set_self_switch(map_id, slots_[slot].events.event(i).id, 0, on);
              return;
            }
        }
      };
      const int x = slots_[slot].ev[ev].x, y = slots_[slot].ev[ev].y;
      push_boulder(map_id, event_id);
      const EventState& e = slots_[slot].ev[ev];
      if (e.x == x && e.y == y) return true;
      press(x, y, false);
      press(e.x, e.y, true);
      return true;
    }
    case Native::RegiFloorP: {  // validate_regirock_steel_puzzle
      bool ok = true;
      for (int e : {75, 77, 74, 68, 73, 69}) ok &= gs.self_switch(map_id, e, 0);
      for (int e : {76, 67, 72, 70}) ok &= !gs.self_switch(map_id, e, 0);
      *ret = Value::of_bool(ok);
      return true;
    }
    case Native::RegiFloorReset:
      for (int e : {75, 77, 76, 67, 74, 68, 73, 72, 70, 69}) gs.set_self_switch(813, e, 0, false);
      return true;
    case Native::RegiPress: case Native::RegiReset: {  // seven letters in order, in variable 1122
      constexpr int kVar = 1122;
      static constexpr char kSolution[] = "ssBSBGG";
      bool reset = id == Native::RegiReset;
      if (!reset) {
        const char* order = gs.variable_str(kVar);
        std::snprintf(buf, sizeof buf, "%.8s%.1s", order ? order : "", arg(0).kind == Value::Str ? arg(0).s : "");
        gs.set_variable_str(kVar, buf);
        if (std::strcmp(buf, kSolution) == 0)
          push_audio(AudioCmd{AudioCmd::Kind::Me, audio::sound_key(audio::Cat::Me, "evolution_start"), 100, 130, 0});
        else
          reset = std::strlen(buf) >= sizeof kSolution - 1;
      }
      if (reset) {
        for (int e : {66, 78, 84, 85, 86, 87, 88}) gs.set_self_switch(map_id, e, 0, false);
        gs.set_variable_str(kVar, "");
      }
      return true;
    }

    // Victory Road, the Pokémon League and the Viridian River.
    case Native::BoulderAtP: {
      int slot, ev;
      *ret = Value::of_bool(find_event(map_id, event_id, &slot, &ev) && slots_[slot].ev[ev].x == num(0, -1) &&
                            slots_[slot].ev[ev].y == num(1, -1));
      return true;
    }
    case Native::RandomTile: {  // (width, height, x variable, y variable)
      const MapSlot* s = current();
      const int w = num(0, 1), h = num(1, 1);
      for (int i = 0; s && w > 0 && h > 0 && i < 2000; ++i) {
        const int x = static_cast<int>(gs.mon_rng.below(static_cast<uint32_t>(w)));
        const int y = static_cast<int>(gs.mon_rng.below(static_cast<uint32_t>(h)));
        if (!tile_passable(*s, x, y, 0)) continue;
        gs.set_variable(num(2, 0), x);
        gs.set_variable(num(3, 0), y);
        break;
      }
      return true;
    }
    // The Sevii Islands.
    case Native::SetBridge:
      gs.bridge = static_cast<uint8_t>(num(0, 2));
      pass_.bridge = gs.bridge;
      return true;
    case Native::BoulderFallsP: {  // a ledge or an open tile below the boulder
      int slot, ev;
      if (!find_event(map_id, event_id, &slot, &ev)) return true;
      const MapSlot& s = slots_[slot];
      const int x = s.ev[ev].x, y = s.ev[ev].y + 1;
      *ret = Value::of_bool(s.map.valid(x, y) && (s.map.terrain_tag_at(x, y, pass_) == 1 || tile_passable(s, x, y, 2)));
      return true;
    }
    case Native::RandomFusion: {  // Selphy's wish: two different species into variables
      const int a = random_species(false);
      int b = a;
      for (int i = 0; i < 50 && b == a; ++i) b = random_species(false);
      gs.set_variable(num(0, 1), a);
      gs.set_variable(num(1, 2), b);
      return true;
    }
    case Native::DayPokemon: *ret = Value::of_int(random_species(arg(0).truthy())); return true;
    case Native::IsLegendaryP: *ret = Value::of_bool(is_legendary(num(0, 0))); return true;
    case Native::FusionOf: {  // a random fusion with this species (0 = any two)
      const int nb = mons_ ? mons_->nb_pokemon() : 0;
      const int a = num(0, 0) > 0 ? num(0, 0) : random_species(false), b = random_species(false);
      *ret = Value::of_int(random(2) ? a * nb + b : b * nb + a);
      return true;
    }
    case Native::CryText: {  // getGenericPokemonCryText
      const int n = num(0, 0);
      const bool bird = (n >= 16 && n <= 18) || n == 21 || n == 22 || (n >= 144 && n <= 146) || n == 227 || n == 417 ||
                        n == 418 || n == 372;
      *ret = Value::of_str(n == 25 ? "Pika!" : bird ? "Squawk!" : n == 163 || n == 164 ? "Hoot!" : "Guaugh!");
      return true;
    }
    case Native::HighestLevel: *ret = Value::of_int(highest_level()); return true;
    case Native::LoungeName: case Native::LoungeBattle: {
      // The lounges' trainers have a random name from the game's lists; a few
      // of them here, picked by class and map tile so that a rematch and the
      // trade after it keep the name.
      static const char* const kMale[] = {"James", "Keith", "Simon", "Oscar", "Felix", "Victor"};
      static const char* const kFemale[] = {"Alice", "Clara", "Emma", "Julia", "Nora", "Sophie"};
      const uint32_t type = static_cast<uint32_t>(num(id == Native::LoungeBattle ? 1 : 0, 0));
      const bool female = type == symbol_hash("COOLTRAINER_F") || type == symbol_hash("LASS") ||
                          type == symbol_hash("BEAUTY") || type == symbol_hash("LADY");
      const char* name = (female ? kFemale : kMale)[(event_id + gs.days) % 6];
      if (id == Native::LoungeName) {
        *ret = Value::of_str(name);
        return true;
      }
      // loungeBattle(speech, class, species...): at the level in variable 240.
      BattleRequest r;
      r.kind = BattleRequest::Kind::Trainer;
      r.trainer_type = type;
      std::snprintf(r.trainer_name, sizeof r.trainer_name, "%s", name);
      std::snprintf(r.end_speech, sizeof r.end_speech, "%s", arg(0).kind == Value::Str ? arg(0).s : "...");
      r.force_level = gs.variable(240) > 0 ? gs.variable(240) : highest_level();
      for (int i = 2; i < argc; ++i)
        if (const uint32_t sp = species_from_value(arg(i))) r.custom[r.custom_count++] = sp;
      if (r.custom_count == 0) return true;
      return request_battle(in, r, ret);
    }
    case Native::FallThrough:  // the hole in Sky Pillar's floor
      pending_land_ = true;
      return true;
    case Native::HeatTone: {  // Ruby Chamber glows redder further down
      const int v = player_.y * 3 / 2;
      start_tone(v, -v, -v, 0, 12);
      return true;
    }
    case Native::CanRelearnP: {
      const int i = num(0, -1);
      *ret = Value::of_bool(i >= 0 && i < gs.party.count && relearnable(gs.party.mons[i], nullptr, 0) > 0);
      return true;
    }
    case Native::RelearnEggMove:
    case Native::RelearnMove: {  // 1 = picked; tutorMove(0) and tutorTeach(0, ...) go on with it
      tutor_slot_ = num(0, -1);
      relearn_move_ = mon::kNone16;
      *ret = Value::of_int(0);
      if (tutor_slot_ < 0 || tutor_slot_ >= gs.party.count) return true;
      relearn_n_ = id == Native::RelearnEggMove ? mon::egg_moves(*mons_, gs.party.mons[tutor_slot_], relearn_, kRelearnMax)
                                                : relearnable(gs.party.mons[tutor_slot_], relearn_, kRelearnMax);
      if (!relearn_n_) return true;
      relearn_at_ = 0;
      show_relearn_page();
      msg_owner_ = &in;
      in.await_message(Interpreter::Await::Choice);
      return false;
    }
    case Native::HallOfFame: case Native::RollCredits: case Native::PbSaveScreen: case Native::ToTitle:
    case Native::OpenRandomizerMenu:
      if (game_pending_) return true;
      game_req_.kind = id == Native::HallOfFame    ? GameRequest::Kind::HallOfFame
                       : id == Native::RollCredits ? GameRequest::Kind::Credits
                       : id == Native::ToTitle     ? GameRequest::Kind::Title
                       : id == Native::OpenRandomizerMenu ? GameRequest::Kind::Randomizer
                                                   : GameRequest::Kind::Save;
      game_pending_ = true;
      game_taken_ = false;
      game_owner_ = &in;
      in.await_message(Interpreter::Await::Fixed, 0);
      return false;

    // Lavender Town.
    case Native::HasNickname: {
      const int i = num(0, -1);
      *ret = Value::of_bool(i >= 0 && i < gs.party.count && gs.party.mons[i].nickname[0] != 0);
      return true;
    }
    case Native::RateNickname: {
      // Name, species, "starts and ends like the species", "starts or ends".
      const int i = num(0, -1);
      if (i < 0 || i >= gs.party.count || !mons_) return true;
      mon::Species s;
      mon::compose_id(*mons_, gs.party.mons[i].species_id(mons_->nb_pokemon()), &s);
      const char *n = mon_name(gs.party.mons[i]), *t = s.name;
      gs.set_variable_str(num(1, 0), n);
      gs.set_variable_str(num(2, 0), t);
      const size_t nl = std::strlen(gs.variable_str(num(1, 0))), tl = std::strlen(t);
      n = gs.variable_str(num(1, 0));
      const bool first = nl && tl && n[0] == t[0], last = nl && tl && n[nl - 1] == t[tl - 1];
      gs.set_variable(num(3, 0), first && last);
      gs.set_variable(num(4, 0), first || last);
      return true;
    }
    case Native::KeepPokemon: {
      const int i = num(0, -1);
      if (i >= 0 && i < gs.party.count) gs.kept = gs.party.mons[i];
      return true;
    }
    case Native::KeptSpecies: case Native::KeptName: case Native::AdoptKept: {
      const uint32_t fallback = species_from_value(Value::of_int(static_cast<int32_t>(symbol_hash("B41H252"))));
      if (!gs.kept.exists() && fallback && mons_)
        mon::create_pokemon(*mons_, fallback, 20, gs.trainer_id, gs.mon_rng, &gs.kept);
      if (!gs.kept.exists() || !mons_) return true;
      const mon::Pokemon& k = gs.kept;
      mon::Species s;
      mon::compose_id(*mons_, k.species_id(mons_->nb_pokemon()), &s);
      static char text[64];
      if (id == Native::KeptSpecies) {
        std::snprintf(text, sizeof text, "B%dH%d", k.body, k.head);
        *ret = Value::of_int(k.head ? static_cast<int32_t>(symbol_hash(text)) : k.body);
      } else if (id == Native::KeptName) {
        std::snprintf(text, sizeof text, "%s", s.name);
        *ret = Value::of_str(text);
      } else {
        mon::Pokemon p = k;
        p.owner_id = gs.trainer_id;
        p.happiness = 220;
        const int where = gs.store_pokemon(p);
        if (where == -2) return say("There's no more room for Pok\xC3\xA9mon!", 0);
        gs.kept = mon::Pokemon{};
        std::snprintf(buf, sizeof buf, "\\PN obtained %s!%s\\me[Pkmn get]", s.name, where >= 0 ? " It was sent to the PC." : "");
        return say(buf, 1);
      }
      return true;
    }
    case Native::FormatNumberToString: {
      static char text[16];
      const int v = num(0, 0);
      if (v >= 1000000) std::snprintf(text, sizeof text, "%d,%03d,%03d", v / 1000000, v / 1000 % 1000, v % 1000);
      else if (v >= 1000) std::snprintf(text, sizeof text, "%d,%03d", v / 1000, v % 1000);
      else std::snprintf(text, sizeof text, "%d", v);
      *ret = Value::of_str(text);
      return true;
    }

    // The Game Corner (D-075). The games check the coins themselves.
    case Native::CoinCount: *ret = Value::of_int(gs.coins); return true;
    case Native::AddCoins: {
      const int c = gs.coins + num(0, 0);
      gs.coins = c < 0 ? 0 : c > kMaxCoins ? kMaxCoins : c;
      gs.touch();
      return true;
    }
    case Native::PbSlotMachine: case Native::PbVoltorbFlip: {
      const bool slots = id == Native::PbSlotMachine;
      if (game_pending_) return true;
      if (gs.item_quantity(symbol_hash("COINCASE")) <= 0)
        return say(slots ? "It's a Slot Machine." : "You can't play unless you have a Coin Case.", 0);
      if (slots && gs.coins <= 0) return say("You don't have any Coins to play!", 0);
      if (gs.coins >= kMaxCoins) return say("Your Coin Case is full!", 0);
      game_req_.kind = slots ? GameRequest::Kind::Slots : GameRequest::Kind::VoltorbFlip;
      game_req_.difficulty = num(0, 1);
      game_pending_ = true;
      game_taken_ = false;
      game_owner_ = &in;
      in.await_message(Interpreter::Await::Fixed, 0);
      return false;
    }

    // Team Rocket's Pokémon trade (the back of the Celadon Café).
    case Native::BaseStatSum: {
      // A species that isn't in the packs can't be sold: far too strong.
      mon::Species s;
      int sum = 0;
      if (mons_ && num(0, 0) > 0 && mon::compose_id(*mons_, static_cast<uint32_t>(num(0, 0)), &s))
        for (int b : s.base) sum += b;
      *ret = Value::of_int(sum ? sum : 9999);
      return true;
    }
    case Native::PbAddForeignPokemon: {
      const uint32_t species = species_from_value(arg(0));
      mon::Pokemon p;
      if (!species || !mon::create_pokemon(*mons_, species, num(1, 5), kTeamRocketId, gs.mon_rng, &p)) return true;
      gs.stamp_obtained(&p, map_id);
      if (gs.store_pokemon(p) == -2) return say("There's no more room for Pok\xC3\xA9mon!", 0);
      gs.set_dex_seen(species);
      gs.set_dex_owned(species);
      std::snprintf(buf, sizeof buf, "\\me[Pkmn get]\\PN received a Pok\xC3\xA9mon from %s.",
                    arg(2).kind == Value::Str ? arg(2).s : "Team Rocket");
      return say(buf, 1);
    }
    // sellPokemon (TRQuests.rb) in four steps; each goes on if the last said yes.
    case Native::SellPick: {
      gs.set_variable(1, -1);
      if (gs.party.count <= 1) return say("... Wait, I can't take your only Pok\xC3\xA9mon!", 0);
      if (sel_pending_) return true;
      sel_req_ = SelectionRequest{};
      sel_req_.min = sel_req_.max = 1;
      sel_req_.can_cancel = sel_req_.fainted_ok = true;
      sel_req_.allowed = 0xFF;
      sel_var_ = 1;
      sel_name_var_ = 2;
      sel_pending_ = true;
      sel_taken_ = false;
      sel_owner_ = &in;
      in.await_message(Interpreter::Await::Fixed, 1);
      return false;
    }
    case Native::SellAsk: case Native::SellOffer: {
      const int slot = gs.variable(1);
      if (slot < 0 || slot >= gs.party.count) return true;
      const mon::Pokemon& p = gs.party.mons[slot];
      mon::Species s;
      if (!mons_ || !mon::compose(*mons_, p.body, p.head, &s)) return true;
      if (id == Native::SellAsk) {
        if (p.personal_id == static_cast<uint32_t>(gs.variable(327)))
          return say("Oh, this is the Pok\xC3\xA9mon you got from the collector, right? Yeah, I can't take that one. "
                     "The collector blabbed to the police so it's too risky.", 0);
        std::snprintf(buf, sizeof buf, "You wanna sell me this %s, is that right?", s.name);
      } else {
        if (!arg(0).truthy()) return say("Stop wasting my time!", 0);
        std::snprintf(buf, sizeof buf, "\\GI could give you $%d for it. Do we have a deal?", sale_value(p, s));
      }
      show_message(buf, true);
      const char* yes_no[2] = {"Yes", "No"};
      show_choices(yes_no, 2, 1);
      msg_owner_ = &in;
      in.await_message(Interpreter::Await::YesNo);
      return false;
    }
    case Native::SellPay: {
      const int slot = gs.variable(1);
      if (!arg(0).truthy() || slot < 0 || slot >= gs.party.count || gs.party.count <= 1) return true;
      mon::Species s;
      if (!mon::compose(*mons_, gs.party.mons[slot].body, gs.party.mons[slot].head, &s)) return true;
      const int paid = sale_value(gs.party.mons[slot], s) * 7 / 10;
      gs.money = gs.money + paid > 999999 ? 999999 : gs.money + paid;
      gs.party.remove(slot);
      gs.touch();
      std::snprintf(buf, sizeof buf, "\\se[Mart buy item]\\GExcellent. And of course, 30%% goes to Team Rocket. So you get $%d. "
                    "Pleasure doing business with you.", paid);
      return say(buf, 1);
    }

    // A party member picked by pbChoosePokemon.
    case Native::PartySpecies: case Native::PartyHp: case Native::IsRental: case Native::PartyHasType: {
      const int slot = num(0, -1);
      *ret = Value::of_int(0);
      if (slot < 0 || slot >= gs.party.count || !mons_) return true;
      const mon::Pokemon& p = gs.party.mons[slot];
      mon::Species s;
      if (id == Native::PartySpecies) *ret = Value::of_int(static_cast<int32_t>(p.species_id(mons_->nb_pokemon())));
      else if (id == Native::PartyHp) *ret = Value::of_int(p.hp);
      else if (id == Native::IsRental) *ret = Value::of_bool(p.body == 41 && p.head == 252);
      else
        *ret = Value::of_bool(mon::compose(*mons_, p.body, p.head, &s) &&
                              (mons_->type_hash(s.type1) == static_cast<uint32_t>(num(1, 0)) ||
                               mons_->type_hash(s.type2) == static_cast<uint32_t>(num(1, 0))));
      return true;
    }
    // Team Rocket's missions in Cerulean and Celadon.
    case Native::GiveRental: {
      const uint32_t species = species_from_value(Value::of_int(static_cast<int32_t>(symbol_hash("B41H252"))));
      mon::Pokemon p;
      if (!species || !mon::create_pokemon(*mons_, species, 20, kTeamRocketId, gs.mon_rng, &p)) return true;
      p.ball = mon::kRocketBall;
      gs.stamp_obtained(&p, map_id);
      gs.set_variable(293, static_cast<int32_t>(p.personal_id));
      if (gs.store_pokemon(p) == -2) return say("There's no more room for Pok\xC3\xA9mon!", 0);
      gs.register_owned(p, mons_->nb_pokemon());
      std::snprintf(buf, sizeof buf, "\\PN obtained %s!\\me[Pkmn get]", mon_name(p));
      return say(buf, 1);
    }
    case Native::ClaimPokemon: {  // the rented Pokémon is the player's now
      const int slot = num(0, -1);
      if (slot < 0 || slot >= gs.party.count) return true;
      gs.party.mons[slot].owner_id = gs.trainer_id;
      gs.touch();
      return true;
    }
    case Native::TrQuestFinish: {
      const uint32_t qid = str_hash(arg(0));
      GameState::Quest* q = gs.find_quest(qid);
      if (q && q->done) return true;
      finish_rocket_quest(qid);
      *ret = Value::of_bool(true);
      return true;
    }
    // Saffron City
    case Native::SetPrice: {  // the clerk's own price in the next Mart (buying; selling pays half)
      const uint32_t item = static_cast<uint32_t>(num(0, 0));
      int i = 0;
      while (i < gs.mart_price_count && gs.mart_prices[i].item != item) ++i;
      if (i >= GameState::kMartPrices || num(1, 0) <= 0) return true;
      gs.mart_prices[i] = {item, num(1, 0)};
      if (i == gs.mart_price_count) ++gs.mart_price_count;
      return true;
    }
    case Native::LeagueTierMenu: return league_menu(in, ret);
    case Native::LeagueTierPicked: *ret = Value::of_int(league_rank(num(0, -1))); return true;
    case Native::UnlockLeagueTiers: return unlock_league_rank(in);
    case Native::EliteFourRematch:
      return league_battle(in, static_cast<uint32_t>(num(0, 0)), arg(1).kind == Value::Str ? arg(1).s : "", num(2, 0),
                           arg(3).kind == Value::Str ? arg(3).s : "", ret);
    case Native::SetWeather: set_weather(static_cast<int>(num(0, 0)), static_cast<int>(num(1, 0))); return true;
    case Native::ClearAllImages: gs.pictures.clear(); return true;
    case Native::PbShowPicture: {
      Pictures::Place at;
      at.centred = num(2, 0) != 0;
      at.x = num(3, 0);
      at.y = num(4, 0);
      at.zoom_x = num(5, 100);
      at.zoom_y = num(6, 100);
      at.opacity = std::clamp(static_cast<int>(num(7, 255)), 0, 255);
      gs.pictures.show(num(0, 0), symbol_hash(argc > 1 && a[1].kind == Value::Str ? a[1].s : ""), at);
      return true;
    }
    // The Bell Tower's dark halves: where the one to the left (0) or right (1)
    // of the map's middle belongs on the screen.
    case Native::DarkHalfX: {
      const int w = slots_[current_].map.width();
      *ret = Value::of_int((w / 2 - player_.x) * 32 + (num(0, 0) ? w * 16 - 64 : -w * 16));
      return true;
    }
    // Mt. Silver's summit: a picture grows while variable 1 is true and
    // shrinks while it isn't, and appears up to variable 3.
    case Native::PulsePicture: {
      const int step = gs.variable(1) ? num(1, 0) : -num(1, 0);
      *ret = Value::of_int(gs.pictures.pulse(num(0, 0), step, num(2, 0), gs.variable(3)));
      return true;
    }
    case Native::MoveFog: slots_[current_].backdrop.fog.oy -= static_cast<float>(num(0, 0)); return true;
    case Native::PurchaseCardBackground: return sell_cards(in, num(0, 1000));
    case Native::PlayerAnimation: animate_tile(num(0, 0), current_, player_.x, player_.y, num(1, 3)); return true;
    case Native::IsNightmareEffect: *ret = Value::of_bool(gs.switch_on(805) && !gs.day()); return true;
    case Native::WeatherType: *ret = Value::of_int(static_cast<int32_t>(gs.weather)); return true;
    case Native::RoamerMap: *ret = Value::of_str(roamer_map_name(static_cast<int>(num(0, 0)))); return true;
    case Native::ResetRoamer:
      if (const int i = static_cast<int>(num(0, -1)); i >= 0 && i < GameState::kRoamers)
        gs.roamers[i].state = GameState::RoamerState::Unmet;
      return true;
    case Native::StrAdd: {
      static char sum[GameState::kTextLen];
      if (arg(0).kind == Value::Str) std::snprintf(buf, sizeof buf, "%s", arg(0).s);
      else std::snprintf(buf, sizeof buf, "%d", static_cast<int>(num(0, 0)));
      std::snprintf(sum, sizeof sum, "%.40s%s", buf, arg(1).kind == Value::Str ? arg(1).s : "");
      *ret = Value::of_str(sum);
      return true;
    }
    case Native::StrLength:
      if (arg(0).kind != Value::Str) std::snprintf(buf, sizeof buf, "%d", static_cast<int>(num(0, 0)));
      *ret = Value::of_int(static_cast<int32_t>(std::strlen(arg(0).kind == Value::Str ? arg(0).s : buf)));
      return true;
    case Native::PartyIv: case Native::PartyName: case Native::BallIs: {
      const int slot = num(0, -1);
      const bool there = slot >= 0 && slot < gs.party.count;
      if (id == Native::PartyName) {
        static char name[mon::kNicknameBytes + 16];
        std::snprintf(name, sizeof name, "%s", there ? mon_name(gs.party.mons[slot]) : "");
        *ret = Value::of_str(name);
      } else if (id == Native::BallIs) {
        *ret = Value::of_bool(there && ball_is(gs.party.mons[slot], static_cast<uint32_t>(num(1, 0))));
      } else {  // HP, Attack, Defense, Sp. Atk, Sp. Def, Speed
        const int stat = num(1, 0);
        *ret = Value::of_int(there && stat >= 0 && stat < mon::kStatCount ? gs.party.mons[slot].iv[stat] : 0);
      }
      return true;
    }
    case Native::ChooseOption: {  // optionsMenu: "A|B|Cancel", the last one cancels
      char list[128];
      const char* ptr[MessageState::kMaxChoices];
      std::snprintf(list, sizeof list, "%s", arg(0).kind == Value::Str ? arg(0).s : "");
      int n = 0;
      for (char* p = list; p && n < MessageState::kMaxChoices; ++n) {
        ptr[n] = p;
        if ((p = std::strchr(p, '|')) != nullptr) *p++ = 0;
      }
      show_choices(ptr, n, n - 1);
      msg_owner_ = &in;
      in.await_message(Interpreter::Await::Choice);
      return false;
    }
    case Native::ConcertLight: {  // apply_concert_lighting (MeloettaQuest.rb)
      static constexpr struct { const char* id; int r, g, b; } kLights[] = {
          {"GUITAR_HIT", -50, -100, -50}, {"VERSE_1", -90, -110, -50}, {"VERSE_2_LIGHT", -40, -80, -30},
          {"VERSE_2_DIM", -60, -100, -50}, {"CHORUS_1", 0, -80, -50}, {"CHORUS_2", 0, -50, -80},
          {"CHORUS_3", 0, -80, -80}, {"CHORUS_END", -68, 0, -102}, {"MELOETTA_1", -60, -50, 20}};
      int rgb[3] = {};
      for (const auto& l : kLights)
        if (symbol_hash(l.id) == static_cast<uint32_t>(num(0, 0))) rgb[0] = l.r, rgb[1] = l.g, rgb[2] = l.b;
      start_tone(rgb[0], rgb[1], rgb[2], 0, num(1, 1) * 3 / 2);
      return true;
    }
    case Native::TypeExpertSay: {
      const char* type = arg(0).kind == Value::Str ? arg(0).s : "";
      const char* name = type;
      for (int t = 0; mons_ && t < mons_->type_total(); ++t)
        if (mons_->type_hash(static_cast<uint8_t>(t)) == symbol_hash(type)) name = mons_->type_name(static_cast<uint8_t>(t));
      const char* text = "";
      switch (num(1, 0)) {
        case 0: text = "Ah! Can you feel the energy in here? This place is great for %s-Pok\xC3\xA9mon!"; break;
        case 1: text = "I'm what you could call an expert on %s-Pok\xC3\xA9mon. I've grown with them for all of my life."; break;
        case 2: text = "I'll give you my \\C[5]special outfit\\C[0] if you can defeat my team using only %s-Pok\xC3\xA9mon."; break;
        case 3:
          show_message("Do you think you can handle that?", true);
          {
            const char* yes_no[2] = {"Yes", "No"};
            show_choices(yes_no, 2, 1);
          }
          msg_owner_ = &in;
          in.await_message(Interpreter::Await::YesNo);
          return false;
        case 4: text = "Select your team! Remember, only %s-type Pok\xC3\xA9mon are allowed!"; break;
        case 5:
          gs.set_variable(kVarTypeExpertsBeaten, gs.variable(kVarTypeExpertsBeaten) + 1);
          text = "Woah! You beat me at my own specialty!";
          break;
        case 6: text = "It's a true testament to your mastery of Pok\xC3\xA9mon typings!"; break;
        case 7: text = "Well then, I'll keep my word. You can have this very special outfit!"; break;
        case 8:
          std::snprintf(buf, sizeof buf, "\\me[Register phone]Type experts defeated: %d/%d",
                        static_cast<int>(gs.variable(kVarTypeExpertsBeaten)), kTypeExpertCount);
          return say(buf, 1);
        default:
          std::snprintf(buf, sizeof buf, "Remember, you're only allowed to use %s-type Pok\xC3\xA9mon!", name);
          return say(buf, 0);
      }
      std::snprintf(buf, sizeof buf, text, name);
      return say(buf, 1);
    }
    case Native::TypeExpertFight: {
      const char* type = arg(0).kind == Value::Str ? arg(0).s : "";
      char id_name[40];
      std::snprintf(id_name, sizeof id_name, "TYPE_EXPERT_%s", type);
      BattleRequest r;
      r.kind = BattleRequest::Kind::Trainer;
      r.trainer_type = symbol_hash(id_name);  // the type has one trainer, whatever the name
      const TypeExpert* e = type_expert(type);
      if (e && e->lose_text) std::snprintf(r.end_speech, sizeof r.end_speech, "%s", e->lose_text);
      for (int i = 0; i < gs.party.count; ++i)
        if (gs.party.mons[i].level > r.force_level) r.force_level = gs.party.mons[i].level;
      return request_battle(in, r, ret);
    }
    case Native::TypeExpertGift: {
      const TypeExpert* e = type_expert(arg(0).kind == Value::Str ? arg(0).s : "");
      const char* clothes = !e ? nullptr : num(1, 0) ? e->clothes2 : e->clothes;
      *ret = Value::of_bool(true);
      if (!clothes) return true;
      gs.add_outfit(symbol_hash(clothes));
      std::snprintf(buf, sizeof buf, "\\me[Key item get]You obtained the \\c[1]%s\\c[0]!", outfit_name(WearKind::Clothes, symbol_hash(clothes)));
      return say(buf, 1);
    }
    case Native::TypeExpertEnd:  // the party is whole again; true after a win
      restore_selection();
      *ret = Value::of_bool(arg(0).kind == Value::Str || arg(0).i != 0);
      return true;
    case Native::FossilsGuyBattle: {
      if (!mons_) return true;
      // FossilManiac.rb: the fossils the player left behind, fused in pairs
      const int level = num(0, 20);
      BattleRequest r;
      r.kind = BattleRequest::Kind::Trainer;
      r.trainer_type = symbol_hash("SUPERNERD");
      std::snprintf(r.trainer_name, sizeof r.trainer_name, "Miguel");
      std::snprintf(r.end_speech, sizeof r.end_speech, "%s", arg(1).kind == Value::Str ? arg(1).s : "...");
      r.force_level = level;
      auto species = [&](const char* s) {
        return species_from_value(Value::of_int(static_cast<int32_t>(symbol_hash(s))));
      };
      auto left = [&](int sw, const char* young, const char* grown, int grows, int sw2, const char* young2, const char* grown2) {
        return gs.switch_on(sw) ? species(level < grows ? young : grown)
                                : gs.switch_on(sw2) ? species(level < grows ? young2 : grown2) : 0u;
      };
      uint32_t fossils[3];
      int n = 0;
      if (const uint32_t f = left(65, "KABUTO", "KABUTOPS", 30, 66, "OMANYTE", "OMASTAR")) fossils[n++] = f;
      if (const uint32_t f = left(589, "ANORITH", "ARMALDO", 30, 90, "LILEEP", "CRADILY")) fossils[n++] = f;
      if (const uint32_t f = left(616, "CRANIDOS", "RAMPARDOS", 50, 617, "SHIELDON", "BASTIODON")) fossils[n++] = f;
      if (const uint32_t s = species(level <= 20 ? "B88H109" : "B89H110")) r.custom[r.custom_count++] = s;
      if (n > 1) r.custom[r.custom_count++] = fossils[1] * static_cast<uint32_t>(mons_->nb_pokemon()) + fossils[0];
      if (n > 0) r.custom[r.custom_count++] = fossils[n - 1];  // the last one also alone
      return request_battle(in, r, ret);
    }
    case Native::PasswordPart: {
      // The password is "Species's Ability"; the notes show it from the last
      // apostrophe on (1), or the few letters around it (0).
      static char part[40];
      const char* pw = arg(0).kind == Value::Str ? arg(0).s : "";
      const char* quote = std::strrchr(pw, '\'');
      if (!quote) quote = pw;
      if (num(1, 0)) std::snprintf(part, sizeof part, "%s", quote);
      else std::snprintf(part, sizeof part, "%.8s", quote - pw >= 3 ? quote - 3 : pw);
      *ret = Value::of_str(part);
      return true;
    }
    case Native::PokedexMissing: {
      int missing = 0;
      mon::BaseSpecies s;
      for (int i = 1; mons_ && i <= mons_->nb_pokemon(); ++i)
        missing += mons_->species(static_cast<uint16_t>(i), &s) && !gs.dex_owned(static_cast<uint32_t>(i));
      *ret = Value::of_int(missing);
      return true;
    }

    case Native::Count: case Native::Unknown: break;
  }
  report_unsupported("unknown native call", static_cast<int>(id));
  return true;
}

}  // namespace pif::world
