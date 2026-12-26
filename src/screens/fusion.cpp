#include "screens/fusion.h"

#include <cstdio>
#include <cstring>

#include "core/symbol.h"
#include "screens/common.h"
#include "ui/theme.h"
#include "ui/wrap.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

namespace {
constexpr int kW = 320, kH = 240, kTopW = 400;
constexpr int kVarFuseCounter = 126;  // VAR_FUSE_COUNTER
constexpr uint32_t kDnaSplicers = symbol_hash("DNASPLICERS");
constexpr uint32_t kSuperSplicers = symbol_hash("SUPERSPLICERS");
constexpr uint32_t kInfinite = symbol_hash("INFINITESPLICERS");
constexpr uint32_t kInfinite2 = symbol_hash("INFINITESPLICERS2");  // with the Super Splicers' mechanics

// "{1} ... {2}" with up to two arguments.
void format2(char* out, int cap, const char* fmt, const char* a, const char* b) {
  int n = 0;
  for (const char* f = fmt; *f && n < cap - 1; ++f) {
    if (f[0] == '{' && (f[1] == '1' || f[1] == '2') && f[2] == '}') {
      const char* arg = f[1] == '1' ? a : b;
      f += 2;
      for (const char* s = arg ? arg : ""; *s && n < cap - 1; ++s) out[n++] = *s;
      continue;
    }
    out[n++] = *f;
  }
  out[n] = 0;
}
}  // namespace

bool FusionScreen::is_splicers(uint32_t item) {
  return item == kDnaSplicers || item == kSuperSplicers || item == kInfinite || item == kInfinite2;
}

int FusionScreen::owned_splicers(const world::GameState& gs, uint32_t out[3]) {
  int n = 0;
  if (gs.item_quantity(kInfinite2) > 0) out[n++] = kInfinite2;
  else if (gs.item_quantity(kInfinite) > 0) out[n++] = kInfinite;
  if (gs.item_quantity(kSuperSplicers) > 0) out[n++] = kSuperSplicers;
  if (gs.item_quantity(kDnaSplicers) > 0) out[n++] = kDnaSplicers;
  return n;
}

bool FusionScreen::start(const mon::MonData* data, world::GameState* gs, uint32_t item, ui::SpriteSource* sprites) {
  if (co_.running() || !data || !gs) return false;
  data_ = data;
  gs_ = gs;
  sprites_ = sprites;
  item_ = item;
  super_ = item == kSuperSplicers || item == kInfinite2;  // isSuperSplicersMechanics
  finished_ = false;
  req_ = Req::None;
  replied_ = false;
  frame_ = 0;
  shown_ = 0;
  forget_mon_ = nullptr;
  pick_ = 0;
  can_pick_ = picking_ = false;
  text_[0] = 0;
  return co_.start(run, this, 32 * 1024);
}

bool FusionScreen::open(const mon::MonData* data, world::GameState* gs, uint32_t item, ui::SpriteSource* sprites) {
  has_pair_ = false;
  boxed_ = nullptr;
  return start(data, gs, item, sprites);
}

bool FusionScreen::open_pair(const mon::MonData* data, world::GameState* gs, uint32_t item, ui::SpriteSource* sprites,
                             const mon::Pokemon& a, const mon::Pokemon& b) {
  pair_[0] = a;
  pair_[1] = b;
  has_pair_ = true;
  boxed_ = nullptr;
  return start(data, gs, item, sprites);
}

bool FusionScreen::open_unfuse(const mon::MonData* data, world::GameState* gs, uint32_t item, ui::SpriteSource* sprites,
                               mon::Pokemon* p) {
  has_pair_ = false;
  boxed_ = p;
  return start(data, gs, item, sprites);
}

void FusionScreen::run(void* self) {
  auto* s = static_cast<FusionScreen*>(self);
  s->flow();
  s->req_ = Req::Done;
  ++s->serial_;
}

int FusionScreen::ask(Req r) {
  req_ = r;
  ++serial_;
  replied_ = false;
  while (!replied_) co_.yield();
  replied_ = false;
  return reply_;
}

void FusionScreen::say(const char* fmt, const char* a, const char* b) {
  format2(text_, sizeof text_, fmt, a, b);
  ask(Req::Message);
}

bool FusionScreen::confirm(const char* fmt, const char* a, const char* b) {
  format2(text_, sizeof text_, fmt, a, b);
  return ask(Req::Confirm) == 1;
}

int FusionScreen::choose(const char* prompt, const char* a, const char* b, const char* c) {
  format2(text_, sizeof text_, prompt, nullptr, nullptr);
  std::snprintf(choices_[0], sizeof choices_[0], "%s", a);
  std::snprintf(choices_[1], sizeof choices_[1], "%s", b);
  n_choices_ = 2;
  if (c) std::snprintf(choices_[n_choices_++], sizeof choices_[2], "%s", c);
  return ask(Req::Choice);
}

int FusionScreen::pick(const char* prompt) {
  format2(text_, sizeof text_, prompt, nullptr, nullptr);
  return ask(Req::Pick);
}

const char* FusionScreen::name_of(const mon::Pokemon& m, char* buf, int cap) const {
  mon::Species sp;
  mon::compose(*data_, m.body, m.head, &sp);
  std::snprintf(buf, cap, "%s", mon::display_name(m, sp));
  return buf;
}

void FusionScreen::learn_move(mon::Pokemon* p, uint16_t move) {
  // pbLearnMove(pkmn, move, ignoreifknown = true, bymachine = false, fast = true)
  mon::MoveInfo mi;
  if (move == mon::kNone16 || !data_->move(move, &mi)) return;
  for (int i = 0; i < mon::kMaxMoves; ++i)
    if (p->moves[i] == move) return;
  char name[mon::kNicknameBytes + 8];
  name_of(*p, name, sizeof name);
  char move_name[48];
  std::snprintf(move_name, sizeof move_name, "%s", mi.name);
  for (int i = 0; i < mon::kMaxMoves; ++i) {
    if (p->moves[i] != mon::kNone16) continue;
    p->moves[i] = move;
    p->pp[i] = mi.pp;
    p->pp_ups[i] = 0;
    say("{1} learned {2}!", name, move_name);
    return;
  }
  for (;;) {
    say("{1} wants to learn {2}, but it already knows four moves.", name, move_name);
    say("Please choose a move that will be replaced with {1}.", move_name);
    text_[0] = 0;
    forget_mon_ = p;
    const int slot = ask(Req::Forget);
    forget_mon_ = nullptr;
    if (slot >= 0 && slot < mon::kMaxMoves) {
      mon::MoveInfo old;
      data_->move(p->moves[slot], &old);
      char old_name[48];
      std::snprintf(old_name, sizeof old_name, "%s", old.name);
      mon::add_learned_move(p, p->moves[slot]);
      p->moves[slot] = move;
      p->pp[slot] = mi.pp;
      p->pp_ups[slot] = 0;
      say("1, 2, and... ... ... Ta-da!");
      say("{1} forgot how to use {2}. And...", name, old_name);
      say("{1} learned {2}!", name, move_name);
      return;
    }
    if (confirm("Give up on learning {1}?", move_name)) {
      say("{1} did not learn {2}.", name, move_name);
      return;
    }
  }
}

// returnItemsToBag: what the halves held goes back to the Bag.
void FusionScreen::item_to_bag(mon::Pokemon* p) {
  if (p->item && gs_->add_item(data_->item_hash(p->item), 1)) p->item = 0;
}

void FusionScreen::use_item() {
  finished_ = true;
  if (item_ != kInfinite && item_ != kInfinite2) gs_->add_item(item_, -1);
  gs_->touch();
}

void FusionScreen::flow() {
  if (has_pair_) {
    fuse_pair(pair_[0], pair_[1]);
    return;
  }
  if (boxed_) {
    shown_ = 1;
    show_body_[0] = boxed_->body;
    show_head_[0] = boxed_->head;
    show_shiny_[0] = boxed_->shiny;
    pick_ = boxed_->sprite;
    unfuse_flow(*boxed_, true);
    return;
  }
  if (gs_->party.count == 0) return;
  const int first = pick("Use on which Pok\xC3\xA9mon?");
  if (first < 0 || first >= gs_->party.count) return;
  const mon::Pokemon& m = gs_->party.mons[first];
  if (m.egg()) {
    say("It cannot be fused!");
    return;
  }
  shown_ = 1;
  show_body_[0] = m.body;
  show_head_[0] = m.head;
  show_shiny_[0] = m.shiny;
  pick_ = m.sprite;
  if (m.fused()) unfuse_flow(gs_->party.mons[first], false);
  else fuse_flow(first);
}

void FusionScreen::fuse_flow(int first) {
  char name1[mon::kNicknameBytes + 8], name2[mon::kNicknameBytes + 8];
  name_of(gs_->party.mons[first], name1, sizeof name1);
  const int second = pick("Fuse with which Pok\xC3\xA9mon?");
  if (second < 0 || second >= gs_->party.count) return;
  const mon::Pokemon& a = gs_->party.mons[first];
  const mon::Pokemon& b = gs_->party.mons[second];
  name_of(b, name2, sizeof name2);
  if (second == first) {
    say("{1} can't be fused with itself!", name1);
    return;
  }
  if (b.egg() || b.fused()) {
    say("{1} can't be fused with {2}.", name2, name1);
    return;
  }
  if (a.hp == 0 || b.hp == 0) {
    say("A fainted Pok\xC3\xA9mon cannot be fused!");
    return;
  }
  const int body = fuse_pair(a, b);
  if (body < 0) return;
  gs_->party.mons[body == 0 ? first : second] = result_;
  gs_->party.remove(body == 0 ? second : first);
  gs_->touch();
}

int FusionScreen::fuse_pair(const mon::Pokemon& a, const mon::Pokemon& b) {
  // FusionPreviewScreen: the two fusions side by side; the player picks one.
  mon::Species f0, f1;
  mon::compose(*data_, a.body, b.body, &f0);  // a's body, b's head
  mon::compose(*data_, b.body, a.body, &f1);
  shown_ = 2;
  show_body_[0] = a.body, show_head_[0] = b.body;
  show_body_[1] = b.body, show_head_[1] = a.body;
  show_shiny_[0] = mon::fused_shiny(a, b), show_shiny_[1] = mon::fused_shiny(b, a);
  std::snprintf(choices_[0], sizeof choices_[0], "%s", f0.name);
  std::snprintf(choices_[1], sizeof choices_[1], "%s", f1.name);
  n_choices_ = 2;
  format2(text_, sizeof text_, "Choose a fusion.", nullptr, nullptr);
  const int sel = ask(Req::Preview);
  if (sel < 0) return -1;
  mon::Pokemon body = sel == 0 ? a : b, head = sel == 0 ? b : a;
  char body_name[mon::kNicknameBytes + 8], head_name[mon::kNicknameBytes + 8];
  name_of(body, body_name, sizeof body_name);
  name_of(head, head_name, sizeof head_name);
  shown_ = 1;
  show_body_[0] = body.body, show_head_[0] = head.body, show_shiny_[0] = mon::fused_shiny(body, head);
  pick_ = 0;
  can_pick_ = SpritePicker::choices(sprites_, body.body, head.body);
  const bool sure = confirm("Fuse {1} and {2}?", body_name, head_name);
  can_pick_ = false;
  if (!sure) return -1;

  // PokemonFusionScene#pbFusionScreen
  format2(text_, sizeof text_, "The Pok\xC3\xA9mon are being fused!", nullptr, nullptr);
  show_body_[1] = head.body, show_head_[1] = 0, show_shiny_[1] = head.shiny;  // the halves, merging
  show_body_[0] = body.body, show_head_[0] = 0, show_shiny_[0] = body.shiny;
  ask(Req::Fusing);
  shown_ = 1;
  show_body_[0] = body.body, show_head_[0] = head.body, show_shiny_[0] = mon::fused_shiny(body, head);
  mon::Species fused_sp;
  mon::compose(*data_, body.body, head.body, &fused_sp);
  char new_name[64];
  std::snprintf(new_name, sizeof new_name, "%s", fused_sp.name);
  say("Congratulations! Your Pok\xC3\xA9mon were fused into {2}!", body_name, new_name);
  const uint32_t new_id = static_cast<uint32_t>(body.body) * data_->nb_pokemon() + head.body;
  if (!gs_->dex_owned(new_id)) {
    gs_->set_dex_seen(new_id);
    gs_->set_dex_owned(new_id);
    say("{1}'s data was added to the Pok\xC3\xA9" "dex", new_name);
  }
  // setAbilityAndNatureAndNickname: FusionSelectOptionsScene's two rows.
  mon::FuseChoices c;
  uint16_t abil[2];
  mon::fusion_ability_choices(fused_sp, abil);
  const char* an0 = data_->ability_name(abil[0]);
  const char* an1 = data_->ability_name(abil[1]);
  const int ac = choose("Select your Pok\xC3\xA9mon's ability.", an0 ? an0 : "-", an1 ? an1 : "-");
  c.ability = abil[ac == 1 ? 1 : 0];
  const char* nn0 = data_->nature_name(body.nature);
  const char* nn1 = data_->nature_name(head.nature);
  const int nc = choose("Select your Pok\xC3\xA9mon's nature.", nn0 ? nn0 : "-", nn1 ? nn1 : "-");
  c.nature = nc == 1 ? head.nature : body.nature;
  // setFusionMoves
  mon::Species bsp, hsp;
  mon::compose(*data_, body.body, 0, &bsp);
  mon::compose(*data_, head.body, 0, &hsp);
  char keep_body[48], keep_head[48];
  format2(keep_body, sizeof keep_body, "Keep {1}'s moveset", bsp.name, nullptr);
  format2(keep_head, sizeof keep_head, "Keep {1}'s moveset", hsp.name, nullptr);
  const int mc = choose("What to do with the moveset?", "Combine movesets", keep_body, keep_head);
  const mon::Pokemon& src = mc == 2 ? head : body;
  for (int i = 0; i < mon::kMaxMoves; ++i) {
    c.moves[i] = src.moves[i];
    c.pp[i] = src.pp[i];
  }
  item_to_bag(&body);
  item_to_bag(&head);
  if (!body.item) body.item = head.item;  // the Bag was full
  if (!mon::fuse(*data_, body, head, super_, c, &result_)) return -1;
  result_.sprite = pick_;
  if (mc == 0)
    for (int i = 0; i < mon::kMaxMoves; ++i) learn_move(&result_, head.moves[i]);
  gs_->set_variable(kVarFuseCounter, gs_->variable(kVarFuseCounter) + 1);
  use_item();
  return sel;
}

void FusionScreen::unfuse_flow(mon::Pokemon& m, bool in_pc) {
  char name[mon::kNicknameBytes + 8];
  name_of(m, name, sizeof name);
  if (!confirm("Should {1} be unfused?", name)) return;
  mon::Species bsp, hsp;
  mon::compose(*data_, m.body, 0, &bsp);
  mon::compose(*data_, m.head, 0, &hsp);
  const bool pc_full = gs_->pc_count() >= world::GameState::kBoxSize * world::GameState::kBoxes;
  if (in_pc && pc_full) {
    say("There's not enough room!");
    return;
  }
  const bool full = !in_pc && gs_->party.count >= mon::kPartySize;
  int keep = 0;
  if (full) {
    if (!gs_->on_trip() && pc_full) {
      say("Your party is full! You can't unfuse {1}.", name);
      return;
    }
    say(gs_->on_trip() ? "Your party is full! Keep which Pok\xC3\xA9mon in party? The other will be released."
                       : "Your party is full! Keep which Pok\xC3\xA9mon in party?");
    keep = choose("Select a Pok\xC3\xA9mon to keep in your party.", bsp.name, hsp.name, "Cancel");
    if (keep != 0 && keep != 1) return;
  }
  say("Unfusing ... ");
  say(" ... ");
  say(" ... ");
  item_to_bag(&m);
  mon::Pokemon head;
  if (!mon::unfuse(*data_, &m, &head, gs_->mon_rng)) return;
  gs_->set_dex_seen(m.body);
  gs_->set_dex_owned(m.body);
  gs_->set_dex_seen(head.body);
  gs_->set_dex_owned(head.body);
  shown_ = 2;
  show_body_[0] = m.body, show_head_[0] = 0, show_shiny_[0] = m.shiny;
  show_body_[1] = head.body, show_head_[1] = 0, show_shiny_[1] = head.shiny;
  if (full) {
    mon::Pokemon to_pc = head;
    if (keep == 1) {
      to_pc = m;
      m = head;
    }
    char pc_name[mon::kNicknameBytes + 8];
    if (gs_->on_trip()) {  // no PC on Pinkan Island
      say("{1} was released.", name_of(to_pc, pc_name, sizeof pc_name));
    } else {
      gs_->store_pokemon(to_pc);
      say("{1} was sent to the PC.", name_of(to_pc, pc_name, sizeof pc_name));
    }
  } else if (in_pc) {
    gs_->store_in_pc(head);
  } else {
    gs_->party.add(head);
  }
  use_item();
  say("Your Pok\xC3\xA9mon were successfully unfused! ");
}

void FusionScreen::enter(ui::Ui& ui) { ui.focus(kContinueId); }

ui::Result FusionScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  ui::draw_ground(p, {0, 0, kW, kH});
  if (picking_) {
    pick_ = picker_.pick();
    picking_ = false;
  }
  if (req_ == Req::None && co_.running()) co_.resume();
  if (serial_ != seen_serial_) {
    seen_serial_ = serial_;
    frame_ = 0;
    switch (req_) {
      case Req::Confirm: ui.focus(kYesId); break;
      case Req::Choice:
      case Req::Preview: ui.focus(kChoice0); break;
      case Req::Pick: ui.focus(kPick0); break;
      case Req::Forget: ui.focus(kForget0); break;
      default: ui.focus(kContinueId); break;
    }
  } else {
    ++frame_;
  }
  auto reply = [&](int v) {
    reply_ = v;
    replied_ = true;
    req_ = Req::None;
  };
  ui::Style cancel_style;
  cancel_style.glyph = "B";
  switch (req_) {
    case Req::Done: return ui::Result::Pop;
    case Req::None: break;
    case Req::Message:
      if (tap_to_continue(ui, kContinueId, kW, kH) || ui.act(Act::Cancel)) {
        ui.consume();
        reply(0);
      }
      break;
    case Req::Fusing:
      ui::ground_text(p, kW / 2, 110, "...", 0.6f, th.dim, Align::Center);
      if (frame_ >= kFuseFrames) reply(0);
      break;
    case Req::Confirm: {
      ui::Style yes, no;
      if (th.pixel) yes.colour = 0x38B858FFu, no.colour = 0xE04848FFu;
      if (ui.button(kYesId, rect_of(8, 72, 148, 96), "Yes", yes)) reply(1);
      else if (ui.button(kNoId, rect_of(164, 72, 148, 96), "No", no) || ui.act(Act::Cancel)) {
        ui.consume();
        reply(0);
      } else if (can_pick_ && ui.button(kSpriteId, rect_of(8, 184, 304, 40), "Choose its sprite")) {
        picker_.open(sprites_, show_body_[0], show_head_[0], pick_, "", show_shiny_[0]);
        picking_ = true;
        return ui::Result::Push;
      }
      break;
    }
    case Req::Choice:
      for (int i = 0; i < n_choices_; ++i)
        if (ui.button(static_cast<ui::Id>(kChoice0 + i), rect_of(8, 40 + i * 52, 304, 44), choices_[i])) {
          reply(i);
          break;
        }
      break;
    case Req::Preview: {
      ui::ground_text(p, kW / 2, 8, "Which fusion?", 0.5f, th.accent, Align::Center);
      for (int i = 0; i < 2; ++i)
        if (ui.button(static_cast<ui::Id>(kChoice0 + i), rect_of(8 + i * 156, 40, 148, 110), choices_[i])) {
          reply(i);
          break;
        }
      if (req_ == Req::Preview &&
          (ui.button(kCancelId, rect_of(8, 196, 304, 36), "Cancel", cancel_style) || ui.act(Act::Cancel))) {
        ui.consume();
        reply(-1);
      }
      break;
    }
    case Req::Pick: {
      ui::ground_text(p, kW / 2, 6, text_, 0.5f, th.accent, Align::Center);
      for (int i = 0; i < gs_->party.count; ++i) {
        const ui::Rect r = rect_of(8 + (i & 1) * 156, 28 + (i >> 1) * 56, 148, 52);
        const bool hit = ui.button(static_cast<ui::Id>(kPick0 + i), r, "", mon_card_style());
        draw_mon_card(p, *data_, gs_->party.mons[i], r, sprites_);
        if (hit) {
          reply(i);
          break;
        }
      }
      if (req_ == Req::Pick &&
          (ui.button(kCancelId, rect_of(8, 200, 304, 34), "Cancel", cancel_style) || ui.act(Act::Cancel))) {
        ui.consume();
        reply(-1);
      }
      break;
    }
    case Req::Forget: {
      ui::ground_text(p, kW / 2, 6, "Forget which move?", 0.5f, th.accent, Align::Center);
      for (int i = 0; i < mon::kMaxMoves && forget_mon_; ++i) {
        mon::MoveInfo mi;
        const char* nm = data_->move(forget_mon_->moves[i], &mi) ? mi.name : "-";
        if (ui.button(static_cast<ui::Id>(kForget0 + i), rect_of(8 + (i & 1) * 156, 28 + (i >> 1) * 56, 148, 50),
                      nm)) {
          reply(i);
          break;
        }
      }
      if (req_ == Req::Forget &&
          (ui.button(static_cast<ui::Id>(kForget0 + 4), rect_of(8, 146, 304, 40), "Don't learn it") ||
           ui.act(Act::Cancel))) {
        ui.consume();
        reply(-1);
      }
      break;
    }
  }
  return ui::Result::Stay;
}

void FusionScreen::draw_top(ui::Painter& p) {
  const bool px = ui::theme().pixel;
  if (px) {
    // Fusion Lab (mock a13): the pale sheet with a title bar.
    ui::draw_top_sheet(p, 0x101828FF);
    ui::draw_top_title(p, "DNA Splicers");
  } else {
    p.rect(0, 0, kTopW, 240, 0x101828FF, 0.75f);
  }
  auto battler = [&](int i, float x, float y, float scale, uint8_t pick = 0) {
    const int h = sprites_ && show_body_[i] ? sprites_->battler(show_body_[i], show_head_[i], pick, show_shiny_[i]) : -1;
    if (h >= 0) p.battler(h, x, y, scale, false, 0.8f);
  };
  if (req_ == Req::Fusing) {
    // The halves slide together, then flash into the fusion.
    const float t = frame_ < kFuseFrames ? static_cast<float>(frame_) / kFuseFrames : 1.0f;
    const float off = 110.0f * (1.0f - t);
    battler(0, kTopW / 2 - 48 - off, 40, 1.0f);
    battler(1, kTopW / 2 - 48 + off, 40, 1.0f);
    if (frame_ > kFuseFrames - 30 && (frame_ % 8) < 4) p.rect(0, 0, kTopW, 240, 0xFFFFFF60, 0.85f);
  } else if (shown_ == 2) {
    battler(0, 4, 0, 2.0f);
    battler(1, kTopW - 4 - 192, 0, 2.0f);
    if (req_ == Req::Preview && px) {
      p.text_ds(100, 174, choices_[0], 0.55f, ui::theme().strong, ui::theme().shadow, Align::Center, 0.82f);
      p.text_ds(kTopW - 100, 174, choices_[1], 0.55f, ui::theme().strong, ui::theme().shadow, Align::Center, 0.82f);
    } else if (req_ == Req::Preview) {
      p.text(100, 176, choices_[0], 0.55f, 0xFFFFFFFF, Align::Center, 0.82f);
      p.text(kTopW - 100, 176, choices_[1], 0.55f, 0xFFFFFFFF, Align::Center, 0.82f);
    }
  } else if (shown_ == 1) {
    battler(0, kTopW / 2 - 96, 0, 2.0f, pick_);
    draw_sprite_credit(p, sprites_, show_body_[0], show_head_[0], pick_, kTopW / 2, 178, Align::Center, 0.82f);
  }
  if (text_[0] && req_ != Req::Pick) {
    if (std::strcmp(text_, wrapped_) != 0) {
      std::snprintf(wrapped_, sizeof wrapped_, "%s", text_);
      line_n_ = ui::wrap_text(p, text_, 0.5f, kTopW - 24, &lines_[0][0], kLineChars, kLines);
    }
    top_message(p, lines_, line_n_, 0.86f);
  }
}

}  // namespace pif::screens
