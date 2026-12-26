#include "screens/evolution.h"
#include "screens/common.h"

#include <cstdio>
#include <cstring>

#include "mon/fusion.h"
#include "ui/theme.h"
#include "ui/wrap.h"

namespace pif::screens {

using ui::Act;
using ui::Align;
using ui::Rect;

namespace {
constexpr int kW = 320, kH = 240, kTopW = 400;
Rect R(int x, int y, int w, int h) {
  return Rect{static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(w), static_cast<int16_t>(h)};
}
// "{1} ... {2}" with up to two arguments.
void format2(char* out, int cap, const char* fmt, const char* a, const char* b) {
  int n = 0;
  for (const char* f = fmt; *f && n < cap - 1; ++f) {
    const char* arg = nullptr;
    if (f[0] == '{' && (f[1] == '1' || f[1] == '2') && f[2] == '}') {
      arg = f[1] == '1' ? a : b;
      f += 2;
      for (const char* s = arg ? arg : ""; *s && n < cap - 1; ++s) out[n++] = *s;
      continue;
    }
    out[n++] = *f;
  }
  out[n] = 0;
}
}  // namespace

bool EvolutionScreen::open(const mon::MonData* data, mon::Pokemon* p, const mon::EvolutionCheck& check,
                           ui::SpriteSource* sprites, DexSink* dex, bool can_cancel) {
  if (co_.running() || !data || !p) return false;
  can_cancel_ = can_cancel;
  reversing_ = false;
  candy_map_ = -1;
  data_ = data;
  p_ = p;
  check_ = check;
  sprites_ = sprites;
  dex_ = dex;
  req_ = Req::None;
  replied_ = false;
  evolved_ = false;
  frame_ = 0;
  old_body_ = new_body_ = p->body;
  old_head_ = new_head_ = p->head;
  old_pick_ = p->sprite;
  old_shiny_ = new_shiny_ = p->shiny;
  old_hat_ = p->hat;
  text_[0] = 0;
  return co_.start(run, this, 32 * 1024);
}

bool EvolutionScreen::open_rare_candy(const mon::MonData* data, mon::Pokemon* p, int map_id, bool day,
                                      ui::SpriteSource* sprites, DexSink* dex) {
  if (!open(data, p, mon::EvolutionCheck{}, sprites, dex)) return false;
  candy_map_ = map_id;
  day_ = day;
  return true;
}

bool EvolutionScreen::open_reverse(const mon::MonData* data, mon::Pokemon* p, ui::SpriteSource* sprites, DexSink* dex) {
  if (!p || !p->fused()) return false;
  mon::EvolutionCheck check;
  check.target = static_cast<uint32_t>(p->head) * static_cast<uint32_t>(data->nb_pokemon()) + p->body;
  if (!open(data, p, check, sprites, dex, false)) return false;
  reversing_ = true;
  new_shiny_ = p->shiny_swapped();
  return true;
}

void EvolutionScreen::run(void* self) {
  auto* s = static_cast<EvolutionScreen*>(self);
  s->flow();
  s->req_ = Req::Done;
  ++s->serial_;
}

int EvolutionScreen::ask(Req r) {
  req_ = r;
  ++serial_;
  replied_ = false;
  while (!replied_) co_.yield();
  replied_ = false;
  return reply_;
}

void EvolutionScreen::say(const char* fmt, const char* a, const char* b) {
  format2(text_, sizeof text_, fmt, a, b);
  ask(Req::Message);
}

bool EvolutionScreen::confirm(const char* fmt, const char* a) {
  format2(text_, sizeof text_, fmt, a, nullptr);
  return ask(Req::Confirm) == 1;
}

void EvolutionScreen::learn_move(uint16_t move) {
  // pbLearnMove(pkmn, move, ignoreifknown = true)
  mon::MoveInfo mi;
  if (!data_->move(move, &mi)) return;
  for (int i = 0; i < mon::kMaxMoves; ++i)
    if (p_->moves[i] == move) return;
  mon::Species sp;
  mon::compose(*data_, p_->body, p_->head, &sp);
  char name[mon::kNicknameBytes + 8];
  std::snprintf(name, sizeof name, "%s", mon::display_name(*p_, sp));
  for (int i = 0; i < mon::kMaxMoves; ++i) {
    if (p_->moves[i] != mon::kNone16) continue;
    p_->moves[i] = move;
    p_->pp[i] = mi.pp;
    p_->pp_ups[i] = 0;
    say("{1} learned {2}!", name, mi.name);
    return;
  }
  for (;;) {
    say("{1} wants to learn {2}, but it already knows four moves.", name, mi.name);
    say("Please choose a move that will be replaced with {1}.", mi.name);
    text_[0] = 0;
    const int slot = ask(Req::Forget);
    if (slot >= 0 && slot < mon::kMaxMoves) {
      mon::MoveInfo old;
      data_->move(p_->moves[slot], &old);
      char old_name[48];
      std::snprintf(old_name, sizeof old_name, "%s", old.name);
      mon::add_learned_move(p_, p_->moves[slot]);
      p_->moves[slot] = move;
      p_->pp[slot] = mi.pp;
      p_->pp_ups[slot] = 0;
      say("1, 2, and... ... ... Ta-da!");
      say("{1} forgot how to use {2}. And...", name, old_name);
      say("{1} learned {2}!", name, mi.name);
      return;
    }
    if (confirm("Give up on learning {1}?", mi.name)) {
      say("{1} did not learn {2}.", name, mi.name);
      return;
    }
  }
}

void EvolutionScreen::rare_candy() {
  mon::Species sp;
  mon::compose(*data_, p_->body, p_->head, &sp);
  ++p_->level;
  p_->exp = data_->min_exp(sp.growth, p_->level);
  mon::change_happiness(data_, p_, mon::Happy::Vitamin, candy_map_);
  int16_t old[mon::kStatCount];
  for (int i = 0; i < mon::kStatCount; ++i) old[i] = static_cast<int16_t>(p_->stats[i]);
  mon::calc_stats(*data_, sp, p_);
  char level[8];
  std::snprintf(level, sizeof level, "%d", p_->level);
  say("{1} grew to Lv. {2}!", mon::display_name(*p_, sp), level);
  auto d = [&](int k) { return p_->stats[k] - old[k]; };
  std::snprintf(text_, sizeof text_, "HP +%d, Attack +%d, Defense +%d, Sp. Atk +%d, Sp. Def +%d, Speed +%d", d(mon::kHp),
                d(mon::kAtk), d(mon::kDef), d(mon::kSpAtk), d(mon::kSpDef), d(mon::kSpeed));
  ask(Req::Message);
  for (int i = 0; i < mon::learnset_size(sp); ++i) {
    const mon::LevelMove lm = mon::learnset_move(sp, i);
    if (lm.level == p_->level) learn_move(lm.move);
  }
  check_ = mon::check_evolution_on_level_up(*data_, *p_, day_);
}

void EvolutionScreen::flow() {
  if (candy_map_ >= 0) rare_candy();
  mon::Species old_sp;
  mon::compose(*data_, p_->body, p_->head, &old_sp);
  char name[mon::kNicknameBytes + 8];
  std::snprintf(name, sizeof name, "%s", mon::display_name(*p_, old_sp));
  uint32_t target = check_.target;
  if (!target && check_.both_halves) {
    choices_[0] = "Evolve head!";
    choices_[1] = "Evolve body!";
    choices_[2] = "Don't evolve";
    format2(text_, sizeof text_, "Both halves of {1} are ready to evolve!", name, nullptr);
    const int c = ask(Req::Choice);
    target = c == 0 ? check_.evolve_head : (c == 1 ? check_.evolve_body : 0);
  }
  if (!target) return;
  if (!mon::split_fusion_id(target, data_->nb_pokemon(), &new_body_, &new_head_)) {
    new_body_ = mon::base_number(target);
    new_head_ = 0;
  }
  format2(text_, sizeof text_, reversing_ ? "" : "What? {1} is evolving!", name, nullptr);
  if (ask(Req::Evolving) == 0) {
    say("Huh? {1} stopped evolving!", name);
    return;
  }
  mon::Species new_sp;
  mon::compose(*data_, new_body_, new_head_, &new_sp);
  char new_name[64];
  std::snprintf(new_name, sizeof new_name, "%s", new_sp.name);
  say(reversing_ ? "{1} has been turned into {2}!" : "Congratulations! Your {1} evolved into {2}!", name, new_name);
  mon::evolve(*data_, p_, target);
  if (reversing_) {
    const uint32_t body_exp = p_->body_exp;
    p_->body_exp = p_->head_exp;
    p_->head_exp = body_exp;
    p_->shiny = new_shiny_;
  }
  evolved_ = true;
  if (dex_ && !dex_->owned(target)) {
    dex_->set_owned(target);
    say("{1}'s data was added to the Pokédex", new_name);
  }
  uint16_t moves[16];
  const int n = mon::evolution_moves(*data_, *p_, moves, 16);
  for (int i = 0; i < n; ++i) learn_move(moves[i]);
}

void EvolutionScreen::enter(ui::Ui& ui) { ui.focus(kContinueId); }

ui::Result EvolutionScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  ui::draw_ground(p, {0, 0, kW, kH});
  if (req_ == Req::None && co_.running()) co_.resume();
  if (serial_ != seen_serial_) {
    seen_serial_ = serial_;
    frame_ = 0;
    if (req_ == Req::Confirm) ui.focus(kYesId);
    if (req_ == Req::Choice) ui.focus(kChoice0);
    if (req_ == Req::Forget) ui.focus(kForget0);
    if (req_ == Req::Message) ui.focus(kContinueId);
  } else {
    ++frame_;
  }
  auto reply = [&](int v) {
    reply_ = v;
    replied_ = true;
    req_ = Req::None;
  };
  switch (req_) {
    case Req::Done: return ui::Result::Pop;
    case Req::None: break;
    case Req::Message:
      if (tap_to_continue(ui, kContinueId, kW, kH) || ui.act(Act::Cancel)) {
        ui.consume();
        reply(0);
      }
      break;
    case Req::Evolving: {
      ui::Style st;
      st.glyph = "B";
      if (can_cancel_ && (ui.button(kNoId, R(60, 176, 200, 44), "Stop evolving", st) || ui.act(Act::Cancel))) {
        ui.consume();
        reply(0);
      } else if (frame_ >= kEvolveFrames) {
        reply(1);
      }
      break;
    }
    case Req::Confirm: {
      ui::Style yes, no;
      if (th.pixel) yes.colour = 0x38B858FFu, no.colour = 0xE04848FFu;
      if (ui.button(kYesId, R(8, 72, 148, 96), "Yes", yes)) reply(1);
      else if (ui.button(kNoId, R(164, 72, 148, 96), "No", no) || ui.act(Act::Cancel)) {
        ui.consume();
        reply(0);
      }
      break;
    }
    case Req::Choice:
      for (int i = 0; i < 3; ++i)
        if (ui.button(static_cast<ui::Id>(kChoice0 + i), R(8, 40 + i * 52, 304, 44), choices_[i])) {
          reply(i);
          break;
        }
      if (req_ == Req::Choice && ui.act(Act::Cancel)) {
        ui.consume();
        reply(2);
      }
      break;
    case Req::Forget: {
      ui::ground_text(p, kW / 2, 6, "Forget which move?", 0.5f, th.accent, Align::Center);
      for (int i = 0; i < mon::kMaxMoves; ++i) {
        mon::MoveInfo mi;
        const char* nm = data_->move(p_->moves[i], &mi) ? mi.name : "-";
        if (ui.button(static_cast<ui::Id>(kForget0 + i), R(8 + (i & 1) * 156, 28 + (i >> 1) * 56, 148, 50), nm)) {
          reply(i);
          break;
        }
      }
      if (req_ == Req::Forget &&
          (ui.button(static_cast<ui::Id>(kForget0 + 4), R(8, 146, 304, 40), "Don't learn it") || ui.act(Act::Cancel))) {
        ui.consume();
        reply(-1);
      }
      break;
    }
  }
  return ui::Result::Stay;
}

void EvolutionScreen::draw_top(ui::Painter& p) {
  if (ui::theme().pixel) {
    // Fusion Lab: the pale sheet with a title bar, a base under the Pokémon.
    ui::draw_top_sheet(p, 0x101828FF);
    ui::draw_top_title(p, "Evolution");
    const uint64_t k = 0xE7010001ull;
    if (!p.has_pixmap(k)) p.put_pixmap(k, ui::px::oval(176, 32, 0xB8D8D8FFu));
    p.pixmap(k, kTopW / 2 - 88, 160, 0.76f);
  } else {
    p.rect(0, 0, kTopW, 240, 0x101828FF, 0.75f);
  }
  // While evolving, the old and new sprites alternate faster and faster.
  bool show_new = evolved_;
  if (req_ == Req::Evolving) {
    const int f = frame_;
    const int period = f < 80 ? 24 : (f < 160 ? 12 : 6);
    show_new = (f / period) & 1;
  }
  const uint16_t body = show_new ? new_body_ : old_body_, head = show_new ? new_head_ : old_head_;
  const uint8_t pick = show_new ? 0 : old_pick_;
  const int h = sprites_ ? sprites_->battler_in_hat(body, head, pick, show_new ? new_shiny_ : old_shiny_, show_new ? mon::Hat{} : old_hat_) : -1;
  if (h >= 0) p.battler(h, kTopW / 2 - 96, 0, 2.0f, false, 0.8f);
  if (req_ != Req::Evolving) draw_sprite_credit(p, sprites_, body, head, pick, kTopW / 2, 178, Align::Center, 0.8f);
  if (req_ == Req::Evolving && (frame_ % 24) < 3) p.rect(0, 0, kTopW, 240, 0xFFFFFF60, 0.85f);
  if (text_[0]) {
    if (std::strcmp(text_, wrapped_) != 0) {
      std::snprintf(wrapped_, sizeof wrapped_, "%s", text_);
      line_n_ = ui::wrap_text(p, text_, 0.5f, kTopW - 24, &lines_[0][0], kLineChars, kLines);
    }
    top_message(p, lines_, line_n_, 0.86f);
  }
}

}  // namespace pif::screens
