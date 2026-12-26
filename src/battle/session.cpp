#include "battle/session.h"

#include <cstdio>
#include <cstring>
#include <new>
#include <utility>

namespace pif::battle {

void BattleSession::push_sound(Sound kind, uint32_t species, int pitch) {
  if (sound_count_ >= kMaxSounds) return;
  sounds_[(sound_head_ + sound_count_++) % kMaxSounds] = SoundEvent{kind, species, pitch, 0, 100};
}

// GameData::Species.play_cry_from_pokemon: a fusion cries with its head's cry.
void BattleSession::push_cry(const Battler& b) {
  if (!b.pokemon) return;
  const Pokemon& p = *b.pokemon;
  const int total = b.totalhp > 0 ? b.totalhp : 1;
  push_sound(Sound::Cry, p.head ? p.head : p.body, 75 + b.hp * 25 / total);
}

bool BattleSession::take_sound(SoundEvent* out) {
  if (sound_count_ == 0) return false;
  *out = sounds_[sound_head_];
  sound_head_ = (sound_head_ + 1) % kMaxSounds;
  --sound_count_;
  return true;
}

bool BattleSession::begin(const BattleSetup& s) {
  if (co_.running() || !s.data || !s.party || s.foe_count <= 0) return false;
  sound_head_ = sound_count_ = 0;
  const int n = s.foe_count < kMaxParty ? s.foe_count : kMaxParty;
  const int n2 = !s.trainer || !s.trainer2 ? 0 : s.foe2_count < kMaxParty ? s.foe2_count : kMaxParty;
  for (int i = 0; i < kMaxSideParty; ++i) foes_[i] = i < n ? s.foe[i] : i < n + n2 ? s.foe2[i - n] : Pokemon{};
  const int np = !s.partner ? 0 : s.partner_count < kMaxParty ? s.partner_count : kMaxParty;
  for (int i = 0; i < kMaxParty; ++i) partners_[i] = i < np ? s.partner_party[i] : Pokemon{};
  for (int i = 0; i < kMaxParty; ++i) start_levels_[i] = i < s.party_count ? s.party[i].level : 0;
  if (s.trainer) trainer_ = *s.trainer;
  battle_.~Battle();  // reset in place: Battle is too big for a temporary on the stack
  new (&battle_) Battle();
  battle_.init(s.data, this, &ai_, s.party, s.party_count, foes_, n, s.player_name, s.trainer ? &trainer_ : nullptr,
               s.seed);
  if (n2 > 0) battle_.add_opponent(*s.trainer2, foes_ + n, n2);
  if (np > 0) battle_.set_partner(*s.partner, partners_, np);
  battle_.set_sides(s.mine_size, s.foe_size);
  battle_.internal_battle = s.internal;
  battle_.peer = s.peer;
  battle_.player_id = s.player_id;
  battle_.money = s.money;
  battle_.money_gain = s.money_gain;
  battle_.exp_gain = s.exp_gain;
  battle_.badge_count = s.badge_count;
  battle_.easy = s.easy;
  battle_.hard = s.hard;
  battle_.switch_style = s.switch_style;
  battle_.level_caps = s.level_caps;
  battle_.no_reviving = s.no_reviving;
  battle_.no_healing = s.no_healing;
  battle_.map_id = s.map_id;
  battle_.time_of_day = s.time_of_day;
  battle_.can_lose = s.can_lose;
  battle_.can_run_flag = s.can_run;
  battle_.no_balls = s.no_balls;
  battle_.default_weather = s.weather;
  battle_.foe_flees = s.foe_flees;
  battle_.safari = s.safari_balls > 0;
  battle_.safari_balls = s.safari_balls;
  view_ = View{};
  req_ = Request{};
  replied_ = false;
  return co_.start(run, this, kStackBytes);
}

void BattleSession::run(void* p) {
  auto* self = static_cast<BattleSession*>(p);
  if (self->battle_.safari) self->battle_.start_safari();
  else self->battle_.start();
  self->req_ = Request{};
  self->req_.kind = Req::Done;
  self->req_.serial = ++self->serial_;
}

const BattleSession::Request& BattleSession::step() {
  if (req_.kind == Req::None && co_.running()) co_.resume();
  return req_;
}

void BattleSession::reply(int value) {
  if (req_.kind == Req::None || req_.kind == Req::Done) return;
  reply_ = value;
  replied_ = true;
  req_ = Request{};
}

void BattleSession::reply_item(uint32_t item, int target) {
  reply_item_ = item;
  reply_target_ = target;
  reply(1);
}

void BattleSession::reply_text(const char* text) {
  std::snprintf(reply_text_, sizeof reply_text_, "%s", text ? text : "");
  reply(1);
}

int BattleSession::ask(const Request& r) {
  req_ = r;
  req_.serial = ++serial_;
  replied_ = false;
  while (!replied_) co_.yield();
  replied_ = false;
  return reply_;
}

void BattleSession::animate(Anim a, int target) {
  Request r;
  r.kind = Req::Anim;
  r.anim = a;
  r.target = target;
  ask(r);
}

// --- Scene ---------------------------------------------------------------------

void BattleSession::display(const char* msg) {
  std::strncpy(view_.message, msg ? msg : "", sizeof view_.message - 1);
  view_.message[sizeof view_.message - 1] = 0;
  Request r;
  r.kind = Req::Message;
  ask(r);
}

bool BattleSession::display_confirm(const char* msg) {
  std::strncpy(view_.message, msg ? msg : "", sizeof view_.message - 1);
  view_.message[sizeof view_.message - 1] = 0;
  Request r;
  r.kind = Req::Confirm;
  return ask(r) != 0;
}

void BattleSession::hp_changed(const Battler& b, int old_hp, bool anim) {
  const int i = b.index;
  if (i < 0 || i >= kMaxBattlers) return;
  if (!anim || !view_.visible[i] || old_hp == b.hp) {
    view_.shown_hp[i] = b.hp;
    return;
  }
  common_animation(symbol_hash(b.hp > old_hp ? "HealthUp" : "HealthDown"), &b, nullptr);
  change_hp(b, old_hp, -1);
}

void BattleSession::hit(const Battler& b, int old_hp, int effectiveness) {
  if (b.index < 0 || b.index >= kMaxBattlers) return;
  if (!view_.visible[b.index] || old_hp == b.hp) view_.shown_hp[b.index] = b.hp;
  else change_hp(b, old_hp, effectiveness);
}

void BattleSession::change_hp(const Battler& b, int old_hp, int hit) {
  const int i = b.index;
  Request r;
  r.kind = Req::Anim;
  r.anim = Anim::Hp;
  r.target = i;
  r.hit = hit;
  r.from_hp = old_hp;
  r.to_hp = b.hp;
  view_.shown_hp[i] = old_hp;
  ask(r);
  view_.shown_hp[i] = b.hp;
}

void BattleSession::effect(Anim a, uint32_t what, int hit, const Battler* user, const Battler* target) {
  if (!animations) return;
  Request r;
  r.kind = Req::Anim;
  r.anim = a;
  r.target = -1;
  r.fx = what;
  r.fx_hit = hit;
  r.fx_user = user ? user->index : -1;
  r.fx_target = target ? target->index : -1;
  ask(r);
}

void BattleSession::move_animation(uint32_t move, int hit, const Battler& user, const Battler* target) {
  effect(Anim::Move, move, hit, &user, target);
}

void BattleSession::common_animation(uint32_t name, const Battler* user, const Battler* target) {
  effect(Anim::Common, name, 0, user, target ? target : user);
}

void BattleSession::play_effect(uint32_t key, int volume, int pitch) {
  if (sound_count_ < kMaxSounds) sounds_[(sound_head_ + sound_count_++) % kMaxSounds] = SoundEvent{Sound::Effect, 0, pitch, key, volume};
}

void BattleSession::play_cry(int battler) {
  if (battler >= 0 && battler < kMaxBattlers) push_cry(battle_.battlers[battler]);
}

void BattleSession::sparkle(const Battler& b) {
  if (b.pokemon && b.display_pokemon()->shiny) common_animation(symbol_hash("Shiny"), &b, nullptr);
}

void BattleSession::start_battle(Battle&) {
  // Wild Pokémon are on the field from the start; trainers send theirs out.
  if (battle_.wild) {
    for (int i = 1; i < 2 * battle_.side_size[1]; i += 2) {
      if (!battle_.battlers[i].pokemon) continue;
      view_.visible[i] = true;
      view_.shown_hp[i] = battle_.battlers[i].hp;
      push_cry(battle_.battlers[i]);
    }
  }
  animate(Anim::Intro, 1);
  if (!battle_.wild) return;
  for (int i = 1; i < 2 * battle_.side_size[1]; i += 2) sparkle(battle_.battlers[i]);
}

void BattleSession::send_out(const Battler& b, bool) {
  view_.visible[b.index] = true;
  view_.shown_hp[b.index] = b.hp;
  push_cry(b);
  animate(Anim::SendOut, b.index);
  sparkle(b);
}

void BattleSession::recall(int idx) {
  if (idx < 0 || idx >= kMaxBattlers) return;
  animate(Anim::Recall, idx);
  view_.visible[idx] = false;
}

void BattleSession::faint(const Battler& b) {
  animate(Anim::Faint, b.index);
  view_.visible[b.index] = false;
}

void BattleSession::ability_splash(const Battler& b) {
  view_.splash = b.index;
  animate(Anim::Splash, b.index);
}

void BattleSession::hide_ability_splash(const Battler&) { view_.splash = -1; }

void BattleSession::end_battle(int) { view_.splash = -1; }

void BattleSession::refresh() {
  for (int i = 0; i < kMaxBattlers; ++i) view_.shown_hp[i] = battle_.battlers[i].hp;
}

int BattleSession::forget_move(const Pokemon& p, int new_move) {
  Request r;
  r.kind = Req::ForgetMove;
  r.idx = 0;
  r.pokemon = &p;
  r.new_move = new_move;
  const int v = ask(r);
  return v >= 0 && v < mon::kMaxMoves ? v : -1;
}

bool BattleSession::item_menu(Battle&, int idx, uint32_t* item, int* target) {
  Request r;
  r.kind = Req::Item;
  r.idx = idx;
  if (ask(r) <= 0) return false;
  *item = reply_item_;
  *target = idx;
  if (!is_poke_ball(*item)) return true;
  // The one foe there is, or whichever the player picks.
  Request t;
  t.kind = Req::Target;
  t.idx = idx;
  int foes = 0;
  for (const Battler& b : battle_.battlers) {
    if (b.fainted() || !b.pokemon || !b.opposes(idx)) continue;
    ++foes;
    *target = b.index;
    t.targets = static_cast<uint8_t>(t.targets | 1 << b.index);
  }
  if (foes > 1) *target = ask(t);
  return *target >= 0;
}

void BattleSession::throw_ball(uint32_t ball, int shakes, bool critical, int target) {
  Request r;
  thrown_at_ = target;
  r.kind = Req::Anim;
  r.anim = Anim::Throw;
  r.target = target;
  r.shakes = shakes;
  r.ball = ball;
  r.critical = critical;
  ask(r);
}

void BattleSession::throw_success() {
  push_sound(Sound::Capture, 0);
  view_.visible[thrown_at_] = false;
  animate(Anim::Caught, thrown_at_);
}

int BattleSession::command_menu(Battle&, int idx, bool first) {
  Request r;
  r.kind = Req::Command;
  r.idx = idx;
  r.first = first;
  const int v = ask(r);
  if (v == 1) view_.message[0] = '\0';  // the Bag shows only its own messages
  return v >= (first ? 0 : -1) && v <= 3 ? v : 0;
}

int BattleSession::fight_menu(Battle& battle, int idx) {
  Request r;
  r.kind = Req::Fight;
  r.idx = idx;
  r.can_shift = battle.can_shift(idx);
  return ask(r);
}

int BattleSession::choose_target(Battle& battle, int idx, Target target) {
  if (target_num_targets(target) != 1 || target == Target::RandomNearFoe) return idx;  // nothing to pick
  Request r;
  r.kind = Req::Target;
  r.idx = idx;
  int n = 0, only = idx;
  for (const Battler& b : battle.battlers) {
    if (!b.pokemon || b.fainted() || !battle.move_can_target(idx, b.index, target)) continue;
    r.targets = static_cast<uint8_t>(r.targets | 1 << b.index);
    only = b.index;
    ++n;
  }
  return n > 1 ? ask(r) : only;
}

void BattleSession::swap_battlers(int a, int b) {
  std::swap(view_.visible[a], view_.visible[b]);
  std::swap(view_.shown_hp[a], view_.shown_hp[b]);
}

int BattleSession::choose(const char* msg, const char* const* options, int n, int cancel_value) {
  std::strncpy(view_.message, msg ? msg : "", sizeof view_.message - 1);
  view_.message[sizeof view_.message - 1] = 0;
  Request r;
  r.kind = Req::Choice;
  r.option_count = n < 4 ? n : 4;
  for (int i = 0; i < r.option_count; ++i) r.options[i] = options[i];
  r.cancel_value = cancel_value;
  return ask(r);
}

int BattleSession::choose_party_member(Battle&, const char* prompt) {
  Request r;
  r.kind = Req::Party;
  r.idx = 0;
  r.can_cancel = true;
  r.prompt = prompt ? prompt : "";
  return ask(r);
}

void BattleSession::dex_entry(const Pokemon& p) {
  if (!dex_pages) return;
  Request r;
  r.kind = Req::DexEntry;
  r.pokemon = &p;
  ask(r);
}

bool BattleSession::nickname(const Pokemon&, const char* species, char* out, size_t size) {
  char msg[96];
  std::snprintf(msg, sizeof msg, "Would you like to give a nickname to %s?", species);
  if (!display_confirm(msg)) return false;
  Request r;
  r.kind = Req::Name;
  r.species = species;
  ask(r);
  std::snprintf(out, size, "%s", reply_text_);
  return true;
}

int BattleSession::party_screen(Battle&, int idx, bool can_cancel) {
  Request r;
  r.kind = Req::Party;
  r.idx = idx;
  r.can_cancel = can_cancel;
  return ask(r);
}

}  // namespace pif::battle
