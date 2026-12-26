#include "screens/battle.h"

#include <cstdio>
#include <cstring>

#include "battle/battle_items.h"
#include "core/symbol.h"
#include "mon/fusion.h"
#include "screens/common.h"
#include "screens/shiny_star.h"
#include "ui/pixel.h"
#include "ui/theme.h"
#include "ui/wrap.h"

namespace pif::screens {

using battle::BattleSession;
using ui::Act;
using ui::Align;
using ui::Rect;
using Req = BattleSession::Req;
using Anim = BattleSession::Anim;

namespace {
constexpr int kW = 320, kH = 240, kTopW = 400;
// Where the Pokémon stand: the middle of the ground under them.
constexpr int kMineX = 96, kMineBase = 178, kFoeX = 304, kFoeBase = 98;
constexpr int kBallGround = kFoeBase - 2;  // the middle of a ball lying there

bool is_mine(int idx) { return (idx & 1) == 0; }

// pbBattlerPosition: how far from the middle of its side a battler stands when
// there are two or three. A little further apart than on the PC's narrower screen.
struct Offset {
  int x, y;
};
Offset spread(int idx, int side_size) {
  static constexpr Offset kTwo[4] = {{-38, -4}, {38, 4}, {38, 4}, {-38, -4}};
  static constexpr Offset kThree[6] = {{-56, -5}, {52, 5}, {0, 0}, {0, 0}, {56, 5}, {-52, -5}};
  if (side_size == 2 && idx < 4) return kTwo[idx];
  if (side_size == 3 && idx < 6) return kThree[idx];
  return {0, 0};
}
constexpr int kSpriteDrop = 10;  // FRONTSPRITE_POSITION_OFFSET, in our pixels
constexpr const char* kCategory[3] = {"Physical", "Special", "Status"};

Rect R(int x, int y, int w, int h) {
  return Rect{static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(w), static_cast<int16_t>(h)};
}

uint32_t hp_colour(int hp, int total) {
  if (total <= 0 || hp * 2 > total) return 0x58D058FF;
  if (hp * 5 > total) return 0xF0C030FF;
  return 0xE05040FF;
}

constexpr int kFlashFrames = 48;  // four flashes of a fifth of a second (BattlerDamageAnimation)

// Frames each animation plays for.
int anim_frames(const BattleSession::Request& r, int total_hp) {
  switch (r.anim) {
    case Anim::Intro: return 40;
    case Anim::SendOut: return 18;
    case Anim::Recall: return 14;
    case Anim::Faint: return 24;
    case Anim::Splash: return 45;
    case Anim::Caught: return 30;
    case Anim::Hp: {
      // About 1 HP bar width per 64 frames, at least a quarter second.
      const int d = r.from_hp > r.to_hp ? r.from_hp - r.to_hp : r.to_hp - r.from_hp;
      const int f = total_hp > 0 ? d * 64 / total_hp : 0;
      const int least = r.hit >= 0 ? kFlashFrames : 15;
      return f < least ? least : (f > 64 ? 64 : f);
    }
    case Anim::Throw: case Anim::Move: case Anim::Common: case Anim::None: break;
  }
  return 1;
}
}  // namespace

Rect BattleScreen::move_rect(int slot) {
  switch (ui::theme().look) {
    case ui::Look::JohtoTouch: return R(8 + (slot & 1) * 154, 12 + (slot >> 1) * 80, 151, 73);
    case ui::Look::KantoClassic: return R(8 + (slot & 1) * 154, 28 + (slot >> 1) * 68, 151, 65);
    case ui::Look::UnovaSleek: return R(8 + (slot & 1) * 154, 28 + (slot >> 1) * 70, 151, 63);
    default: return R(8 + (slot & 1) * 156, 8 + (slot >> 1) * 84, 148, 78);
  }
}
Rect BattleScreen::member_rect(int i) { return R(8 + (i & 1) * 156, 8 + (i >> 1) * 62, 148, 56); }

Rect BattleScreen::target_rect(int battler, int side_size) {
  // As they stand: the foes above, right to left; the player's side below, left to right.
  const int w = side_size == 3 ? 98 : 148, step = w + (side_size == 3 ? 5 : 8);
  const int column = is_mine(battler) ? battler / 2 : side_size - 1 - battler / 2;
  const int x = side_size == 1 ? (kW - w) / 2 : 8 + column * step;
  return R(x, is_mine(battler) ? 106 : 28, w, 64);
}

Rect BattleScreen::hp_rect(int battler, int side_size) {
  const bool mine = is_mine(battler);
  // From the top as they stand from the left; the foes' first stands rightmost.
  if (side_size <= 1) return mine ? R(212, 120, 176, 46) : R(12, 14, 176, 34);
  const int h = side_size == 2 ? 34 : 26, row = mine ? battler / 2 : side_size - 1 - battler / 2;
  return mine ? R(216, (side_size == 2 ? 112 : 104) + row * (h + 1), 176, h) : R(8, 5 + row * (h + 1), 176, h);
}

void BattleScreen::open(BattleSession* session, const mon::MonData* data, ui::SpriteSource* sprites,
                        battle::Peer* peer) {
  s_ = session;
  data_ = data;
  sprites_ = sprites;
  peer_ = peer;
  panel_ = Panel::Wait;
  serial_ = 0;
  frame_ = 0;
  outro_ = 0;
  naming_ = false;
  info_ = false;
  line_n_ = 0;
  wrapped_[0] = 0;
  fx_.stop();
  throw_.clear();
}

void BattleScreen::enter(ui::Ui& ui) { ui.focus(kContinueId); }

void BattleScreen::on_new_request(ui::Ui& ui, const BattleSession::Request& r) {
  frame_ = 0;
  pointed_ = -1;
  switch (r.kind) {
    case Req::Message: panel_ = Panel::Message; break;
    case Req::Anim: panel_ = Panel::Wait; start_effect(r); break;
    case Req::Command:
      // The cursor starts on FIGHT (upstream remembers the last command; the
      // big FIGHT target makes that unnecessary).
      panel_ = Panel::Command;
      ui.focus(kFightId);
      break;
    case Req::Fight: {
      panel_ = Panel::Fight;
      ui.focus(kMove0);
      break;
    }
    case Req::Target:
      // pbFirstTarget: a foe if one can be hit, the nearest to straight ahead.
      panel_ = Panel::Target;
      for (int i = battle::kMaxBattlers - 1; i >= 0; --i)
        if (r.targets >> i & 1 && (pointed_ < 0 || is_mine(pointed_) || !is_mine(i))) pointed_ = i;
      ui.focus(static_cast<ui::Id>(kTarget0 + pointed_));
      break;
    case Req::DexEntry: panel_ = Panel::Wait; break;
    case Req::Party: panel_ = Panel::Party; ui.focus(kMember0); break;
    case Req::Item: {
      panel_ = Panel::Bag;
      item_n_ = page_n_ = page_ = 0;
      auto add = [&](uint32_t item) {
        if (!peer_ || item_n_ >= kMaxItems || !peer_->has_item(item)) return;
        const int pocket = static_cast<int>(battle::battle_item_pocket(item));
        if (page_n_ == 0 || page_pocket_[page_n_ - 1] != pocket || item_n_ - page_first_[page_n_ - 1] >= kPageItems) {
          if (page_n_ >= kMaxPages) return;
          page_pocket_[page_n_] = static_cast<uint8_t>(pocket);
          page_first_[page_n_++] = static_cast<uint8_t>(item_n_);
        }
        items_[item_n_++] = item;
      };
      for (int pocket = 0; pocket < static_cast<int>(battle::ItemPocket::Balls); ++pocket)
        for (int i = 0; i < battle::battle_item_count(); ++i)
          if (static_cast<int>(battle::battle_item_pocket(battle::battle_item_at(i))) == pocket)
            add(battle::battle_item_at(i));
      if (!s_->battle().no_balls)
        for (int i = 0; i < battle::ball_count(); ++i) add(battle::ball_at(i));
      // Wild battles open on the balls.
      for (int i = page_n_ - 1; i >= 0 && s_->battle().wild; --i)
        if (page_pocket_[i] == static_cast<int>(battle::ItemPocket::Balls)) page_ = i;
      ui.focus(item_n_ ? kItem0 : kBackId);
      break;
    }
    case Req::Confirm: panel_ = Panel::Confirm; ui.focus(kYesId); break;
    case Req::Choice: panel_ = Panel::Confirm; ui.focus(kOption0); break;
    case Req::ForgetMove: panel_ = Panel::Forget; ui.focus(kForget0); break;
    case Req::Done: panel_ = Panel::Done; break;
    case Req::Name: panel_ = Panel::Wait; break;
    case Req::None: break;
  }
}

battle::FxPoint BattleScreen::stands_at(int idx) const {
  // apply_metrics_to_sprite: how far each picture's feet are from its bottom.
  // Both sides show the front picture, so both go by its numbers.
  const bool mine = is_mine(idx);
  const Offset off = spread(idx, s_->battle().side_size[idx & 1]);
  float x = (mine ? kMineX : kFoeX) + off.x, y = (mine ? kMineBase : kFoeBase) + kSpriteDrop + off.y;
  const battle::Battler& bt = s_->battle().battlers[idx];
  mon::BaseSpecies body;
  if (bt.pokemon && data_ && data_->species(bt.display_pokemon()->body, &body)) {
    x += mine ? -body.front_x : body.front_x;
    y += body.front_y - body.altitude;
  }
  return {x, y};
}

void BattleScreen::start_effect(const BattleSession::Request& r) {
  static constexpr const char* kHit[3] = {"se/battle damage normal", "se/battle damage weak", "se/battle damage super"};
  if (r.anim == Anim::Hp && r.hit >= 0 && r.hit < 3) s_->play_effect(symbol_hash(kHit[r.hit]), 80, 100);
  if (r.anim == Anim::Throw) {
    const battle::FxPoint at = stands_at(r.target);
    throw_at_ = r.target;
    throw_.start(r.ball, r.shakes, r.critical, {at.x, at.y - 48}, kBallGround + spread(r.target, s_->battle().side_size[r.target & 1]).y);
    throw_sound();
  }
  if (r.anim != Anim::Move && r.anim != Anim::Common) return;
  fx_.stop();
  const battle::FxPack* pack = art_ ? art_->pack() : nullptr;
  if (!pack) return;
  battle::FxPoint places[battle::FxPlayer::kPlaces];
  static_assert(battle::FxPlayer::kPlaces == battle::kMaxBattlers);
  for (int i = 0; i < battle::kMaxBattlers; ++i) {
    const battle::FxPoint at = stands_at(i);
    places[i] = {at.x, at.y - 48};
  }
  bool swapped = false;
  const int id = r.anim == Anim::Move ? pack->move(r.fx, !is_mine(r.fx_user), r.fx_hit, &swapped) : pack->common(r.fx);
  if (id != battle::kNoFx && fx_.start(*pack, id, r.fx_user, r.fx_target, swapped, places) && !art_->prepare(fx_.anim())) fx_.stop();
}

void BattleScreen::throw_sound() {
  const BallThrow::Sound snd = throw_.sound(frame_);
  if (snd.name) s_->play_effect(symbol_hash(snd.name), snd.volume, 100);
}

bool BattleScreen::anim_done(const BattleSession::Request& r) const {
  if (r.anim == Anim::Throw) return frame_ >= throw_.frames();
  if (r.anim == Anim::Move || r.anim == Anim::Common) return !fx_.playing();
  const int total = r.target >= 0 && r.target < battle::kMaxBattlers ? s_->battle().battlers[r.target].totalhp : 1;
  return frame_ >= anim_frames(r, total);
}

int BattleScreen::shown_hp(int idx) const {
  const BattleSession::Request& r = s_->request();
  if (r.kind == Req::Anim && r.anim == Anim::Hp && r.target == idx) {
    const int total = s_->battle().battlers[idx].totalhp;
    const int n = anim_frames(r, total);
    const int f = frame_ < n ? frame_ : n;
    return r.from_hp + (r.to_hp - r.from_hp) * f / n;
  }
  return s_->view().shown_hp[idx];
}

ui::Result BattleScreen::update(ui::Ui& ui) {
  const ui::Result result = answer(ui);
  // Once answered, on to what follows at once: a frame between the two would
  // show the last message again, or a Pokémon that has just fainted.
  if (s_ && result == ui::Result::Stay && s_->request().kind == Req::None) {
    const BattleSession::Request& next = s_->step();
    serial_ = next.serial;
    on_new_request(ui, next);
  }
  return result;
}

ui::Result BattleScreen::answer(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  ui::draw_ground(p, {0, 0, kW, kH});
  if (!s_) return ui::Result::Pop;
  const BattleSession::Request& r = s_->step();
  if (r.serial != serial_) {
    serial_ = r.serial;
    on_new_request(ui, r);
  } else {
    ++frame_;
  }

  switch (r.kind) {
    case Req::Done:
      if (++outro_ >= kOutroFrames) return ui::Result::Pop;
      return ui::Result::Stay;
    case Req::Anim:
      // The panel stays greyed while the scene animates; A/B speed nothing up
      // (animations are short), as upstream.
      ui::ground_text(p, kW / 2, kH / 2 - 8, "...", 0.6f, th.dim, Align::Center);
      if (fx_.step())
        for (const battle::FxSound& snd : fx_.sounds()) {
          if (snd.key) s_->play_effect(snd.key, snd.volume, snd.pitch);
          else s_->play_cry(fx_.cry());
        }
      if (r.anim == Anim::Throw && frame_ > 0) throw_sound();
      if (anim_done(r)) s_->reply(0);
      return ui::Result::Stay;
    case Req::Message: {
      // Tap anywhere (or A / B) continues; the message closes by itself after
      // a moment like upstream's battle messages.
      const bool tap = ui.button(kContinueId, R(0, 0, kW, kH), "\xE2\x96\xBC  Tap to continue");
      if (tap || ui.act(Act::Cancel) || frame_ >= kMessageFrames) {
        ui.consume();
        s_->reply(0);
      }
      return ui::Result::Stay;
    }
    case Req::Command: command_panel(ui, r); break;
    case Req::Fight: fight_panel(ui, r); break;
    case Req::Target: target_panel(ui, r); break;
    case Req::Party: party_panel(ui, r); break;
    case Req::Item: bag_panel(ui); break;
    case Req::Confirm: confirm_panel(ui); break;
    case Req::Choice: choice_panel(ui, r); break;
    case Req::ForgetMove: forget_panel(ui, r); break;
    case Req::Name:
      if (naming_) {  // back from the keyboard
        naming_ = false;
        s_->reply_text(keyboard_.text());
        break;
      }
      keyboard_.open_nickname(r.species);
      naming_ = true;
      next_ = &keyboard_;
      return ui::Result::Push;
    case Req::DexEntry:
      if (!reading_ && dex_page_ && (next_ = dex_page_(*r.pokemon, dex_user_))) {
        reading_ = true;
        return ui::Result::Push;
      }
      reading_ = false;  // back from it
      s_->reply(0);
      break;
    case Req::None: break;
  }
  return ui::Result::Stay;
}

// Quick throw (Y): the last ball thrown, or the first ball in the Bag.
uint32_t BattleScreen::quick_ball(const BattleSession::Request& r) const {
  const battle::Battle& b = s_->battle();
  if (!b.wild || !r.first || !peer_ || b.no_balls) return 0;
  if (last_ball_ && peer_->has_item(last_ball_)) return last_ball_;
  for (int i = 0; i < battle::ball_count(); ++i)
    if (peer_->has_item(battle::ball_at(i))) return battle::ball_at(i);
  return 0;
}

// Who can still fight, a ball each.
void BattleScreen::draw_balls(ui::Painter& p, int side, int x, int y) const {
  const battle::Battle& b = s_->battle();
  const int n = b.party_size(side);
  for (int i = 0; i < 6; ++i) ui::draw_party_ball(p, x + i * 13, y, i >= n || !b.party_of(side)[i].exists() ? 2 : b.party_of(side)[i].able() ? 0 : 1);
}

int BattleScreen::command_buttons(ui::Ui& ui, const Command (&commands)[4]) {
  // Fight, Bag, Pokémon, Run.
  static constexpr Rect kJohto[4] = {{20, 30, 281, 105}, {8, 150, 111, 73}, {202, 150, 111, 73}, {124, 172, 73, 51}};
  static constexpr Rect kKanto[4] = {{8, 28, 151, 81}, {162, 28, 151, 81}, {8, 112, 151, 81}, {162, 112, 151, 81}};
  static constexpr Rect kUnova[4] = {{70, 30, 181, 111}, {8, 152, 101, 45}, {212, 152, 101, 45}, {116, 166, 89, 41}};
  ui::Painter& p = ui.painter();
  const ui::Look look = ui::theme().look;
  const Rect* rects = look == ui::Look::JohtoTouch ? kJohto : look == ui::Look::KantoClassic ? kKanto : kUnova;
  int picked = -1;
  for (int i = 0; i < 4; ++i) {
    const Command& c = commands[i];
    const Rect r = rects[i];
    ui::Style st;
    st.ghost = true;
    st.disabled = c.disabled;
    if (ui.button(c.id, r, "", st)) picked = i;
    const bool sel = ui.focused() == c.id;
    const uint32_t base = c.disabled ? ui::kDisabled : c.colour;
    float cy = r.y + (r.h - 3) / 2.0f;
    if (look == ui::Look::KantoClassic) cy = r.y + (r.h - 6) / 2.0f;
    if (look == ui::Look::UnovaSleek && i == 0) {
      ui::draw_fight_oval(p, r, sel);
    } else {
      ui::draw_capsule(p, r, base, sel);
    }
    ui::draw_label(p, r.x + r.w / 2 + (look == ui::Look::KantoClassic ? 6 : 0), cy, c.label, base, i == 0 && look != ui::Look::KantoClassic);
  }
  return picked;
}

bool BattleScreen::quick_button(ui::Ui& ui, uint32_t ball) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  ui::Style st;
  st.ghost = true;
  char count[16], label[48];
  std::snprintf(count, sizeof count, "%d", peer_->quantity(ball));
  std::snprintf(label, sizeof label, "%s x%s", peer_->item_name(ball), count);
  Rect r;
  if (th.look == ui::Look::JohtoTouch) {
    r = R(122, 137, 77, 32);
    const bool sel = ui.focused() == kQuickId;
    ui::draw_slot(p, R(138, 137, 45, 32), 15, sel ? 0xF8E8A0FFu : 0xF8F8F8FFu, sel ? 0xF8D030FFu : 0x101820FFu, 0.4f);
    draw_poke_ball(p, ball, 153, 153, 0, false, 0.42f);
    p.text(178, 153, count, 0.4f, 0x404040FFu, Align::Right, 0.42f);
    p.text(164, 141, "Y", 0.4f, 0x8090A0FFu, Align::Left, 0.42f);
  } else if (th.look == ui::Look::KantoClassic) {
    r = R(8, 198, 305, 37);
    const bool sel = ui.focused() == kQuickId;
    ui::draw_card(p, r, sel);
    draw_poke_ball(p, ball, 30, 216, 0, false, 0.42f);
    p.text_ds(46, 209, label, 0.5f, th.text, th.shadow, Align::Left, 0.42f);
    p.text(304, 210, "Y: throw", 0.4f, 0x7088A0FFu, Align::Right, 0.42f);
  } else {
    r = R(8, 204, 101, 29);
    ui::draw_capsule(p, r, 0x40444EFFu, ui.focused() == kQuickId);
    draw_poke_ball(p, ball, 24, 218, 0, false, 0.42f);
    std::snprintf(label, sizeof label, "Ball x%s", count);
    p.text(38, 212, label, 0.4f, th.text, Align::Left, 0.42f);
    p.text(102, 212, "Y", 0.4f, th.dim, Align::Right, 0.42f);
  }
  return ui.button(kQuickId, r, "", st) || ui.act(Act::Aux);
}

bool BattleScreen::styled_commands(ui::Ui& ui, const BattleSession::Request& r, uint32_t quick) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  battle::Battle& b = s_->battle();
  switch (th.look) {
    case ui::Look::JohtoTouch:
      draw_balls(p, 0, 10, 12);
      draw_balls(p, 1, 232, 12);
      break;
    case ui::Look::KantoClassic: {
      char title[64];
      std::snprintf(title, sizeof title, "What will %s do?", b.battlers[r.idx].name);
      ui::draw_bar_title(p, title);
      break;
    }
    default:
      ui::draw_footer(p, {0, 0, kW, 21});
      p.rect(0, 20, kW, 1, 0xF8F8F8FFu, 0.31f);
      draw_balls(p, 0, 8, 5);
      if (b.wild) p.text(312, 4, "WILD", 0.4f, th.dim, Align::Right);
      else draw_balls(p, 1, 235, 5);
      break;
  }
  // Not the first to be given an order: back to the one before. Run shows in
  // trainer battles too; the engine answers "No! There's no running...".
  const Command commands[4] = {{kFightId, "FIGHT", 0xE83838FFu, false},
                               {kBagId, "BAG", 0xE8B018FFu, false},
                               {kPartyId, "POK\xC3\xA9MON", 0x38B048FFu, false},
                               {r.first ? kRunId : kBackId, r.first ? "RUN" : "BACK", 0x3878E0FFu, false}};
  const int hit = command_buttons(ui, commands);
  if (hit >= 0) {
    s_->reply(hit < 3 || r.first ? hit : -1);
    return true;
  }
  if (quick && quick_button(ui, quick)) {
    ui.consume();
    last_ball_ = quick;
    pending_quick_ = quick;
    s_->reply(1);
    return true;
  }
  if (!ui.act(Act::Cancel)) return false;
  ui.consume();
  // B moves the cursor to Run first, then picks it (upstream's command menu).
  if (r.first && ui.focused() != kRunId) {
    ui.focus(kRunId);
    return false;
  }
  s_->reply(r.first ? 3 : -1);
  return true;
}

void BattleScreen::command_panel(ui::Ui& ui, const BattleSession::Request& r) {
  battle::Battle& b = s_->battle();
  const bool px = ui::theme().pixel;
  if (b.safari) return safari_panel(ui);
  const uint32_t quick = quick_ball(r);
  if (ui::theme().look != ui::Look::FusionLab) {
    styled_commands(ui, r, quick);
    return;
  }
  ui::Style fight, bag, party;
  fight.primary = true;
  if (px) {  // mock a1 colours
    fight.colour = 0xE85858FFu;
    bag.colour = 0xF0B030FFu;
    party.colour = 0x38B858FFu;
  }
  if (ui.button(kFightId, R(8, 8, 304, 112), "FIGHT", fight)) return s_->reply(0);
  if (ui.button(kBagId, R(8, 128, 148, 60), "Bag", bag)) return s_->reply(1);
  if (ui.button(kPartyId, R(164, 128, 148, 60), "Pok\xC3\xA9mon", party)) return s_->reply(2);
  if (quick) {
    char label[48];
    std::snprintf(label, sizeof label, "%s x%d", peer_->item_name(quick), peer_->quantity(quick));
    ui::Style st;
    st.glyph = "Y";
    if (px) st.colour = 0x9060C0FFu;
    if (ui.button(kQuickId, R(112, 196, 200, 38), label, st) || ui.act(Act::Aux)) {
      ui.consume();
      // Bag command, then the ball: the engine asks for the item next.
      last_ball_ = quick;
      pending_quick_ = quick;
      return s_->reply(1);
    }
  }
  ui::Style run;
  run.glyph = "B";
  if (px) run.colour = 0x4888D8FFu;
  if (!r.first) {
    // Not the first to be given an order: back to the one before.
    run.colour = 0;
    if (ui.button(kBackId, R(112, 196, 96, 38), "Back", run) || ui.act(Act::Cancel)) {
      ui.consume();
      return s_->reply(-1);
    }
    return;
  }
  // Run shows in trainer battles too; the engine answers "No! There's no running...".
  if (ui.button(kRunId, quick ? R(8, 196, 96, 38) : R(112, 196, 96, 38), "Run", run)) return s_->reply(3);
  // B moves the cursor to Run first, then picks it (upstream's command menu).
  if (ui.act(Act::Cancel)) {
    ui.consume();
    if (ui.focused() == kRunId) return s_->reply(3);
    ui.focus(kRunId);
  }
}

// pbSafariCommandMenu: Ball, Bait, Rock, Run.
void BattleScreen::safari_panel(ui::Ui& ui) {
  if (ui::theme().look != ui::Look::FusionLab) {
    char title[32];
    std::snprintf(title, sizeof title, "Safari Balls: %d", s_->battle().safari_balls);
    if (ui::theme().look == ui::Look::KantoClassic) ui::draw_bar_title(ui.painter(), title);
    else ui::ground_text(ui.painter(), 10, 8, title, 0.45f, 0);
    static constexpr Command kCommands[4] = {{kFightId, "BALL", 0x58A848FFu, false},
                                             {kBagId, "BAIT", 0xE8B018FFu, false},
                                             {kPartyId, "ROCK", 0xA88860FFu, false},
                                             {kRunId, "RUN", 0x3878E0FFu, false}};
    const int hit = command_buttons(ui, kCommands);
    if (hit >= 0) return s_->reply(hit);
    if (ui.act(Act::Cancel)) {
      ui.consume();
      if (ui.focused() == kRunId) return s_->reply(3);
      ui.focus(kRunId);
    }
    return;
  }
  ui::Style ball, bait, rock, run;
  ball.primary = true;
  run.glyph = "B";
  if (ui::theme().pixel) {
    ball.colour = 0x58A848FFu;
    bait.colour = 0xF0B030FFu;
    rock.colour = 0xA88860FFu;
    run.colour = 0x4888D8FFu;
  }
  char label[32];
  std::snprintf(label, sizeof label, "Safari Ball x%d", s_->battle().safari_balls);
  if (ui.button(kFightId, R(8, 8, 304, 112), label, ball)) return s_->reply(0);
  if (ui.button(kBagId, R(8, 128, 148, 60), "Bait", bait)) return s_->reply(1);
  if (ui.button(kPartyId, R(164, 128, 148, 60), "Rock", rock)) return s_->reply(2);
  if (ui.button(kRunId, R(112, 196, 96, 38), "Run", run)) return s_->reply(3);
  if (ui.act(Act::Cancel)) {
    ui.consume();
    if (ui.focused() == kRunId) return s_->reply(3);
    ui.focus(kRunId);
  }
}

// A move's button in the other styles, over a hit area.
void BattleScreen::draw_move(ui::Painter& p, const battle::Move& m, Rect r, bool usable, bool selected) const {
  const ui::Theme& th = ui::theme();
  const uint32_t type = m.type() >= 0 ? ui::type_colour(data_->type_hash(static_cast<uint8_t>(m.type()))) : th.edge;
  const uint32_t base = usable ? type : ui::kDisabled;
  const char* type_name = m.type() >= 0 ? data_->type_name(static_cast<uint8_t>(m.type())) : nullptr;
  char pp[24];
  std::snprintf(pp, sizeof pp, "%d/%d", m.pp, m.total_pp);
  const bool low = m.total_pp > 0 && m.pp * 4 <= m.total_pp;
  switch (th.look) {
    case ui::Look::JohtoTouch:
      ui::draw_capsule(p, r, base, selected);
      p.text_ds(r.cx(), r.y + 14, m.info.name, 0.5f, 0xFFFFFFFFu, ui::px::shade(base, .4), Align::Center, 0.55f);
      ui::draw_slot(p, R(r.x + 8, r.y + 38, 135, 23), 6, 0xF8F8F0FFu, ui::px::shade(base, .55), 0.5f);
      if (type_name) ui::draw_type_tag(p, r.x + 13, r.y + 43, 50, type_name, type, 0.55f);
      p.text(r.x + 84, r.y + 44, "PP", 0.4f, 0x808080FFu, Align::Left, 0.55f);
      p.text(r.x + 137, r.y + 43, pp, 0.5f, low ? th.danger : 0x404040FFu, Align::Right, 0.55f);
      return;
    case ui::Look::KantoClassic: {
      ui::draw_card(p, r, selected);
      if (selected) ui::draw_cursor(p, r.x + 9, r.y + 12, 0.55f);
      const uint32_t ink = usable ? th.text : 0xA0A8B0FFu;
      p.text_ds(r.x + 20, r.y + 10, m.info.name, 0.5f, ink, th.shadow, Align::Left, 0.55f);
      if (type_name) ui::draw_type_tag(p, r.x + 12, r.y + 38, 50, type_name, base, 0.55f);
      char line[32];
      std::snprintf(line, sizeof line, "PP %s", pp);
      p.text_ds(r.x + r.w - 12, r.y + 38, line, 0.5f, low ? 0xE08020FFu : ink, th.shadow, Align::Right, 0.55f);
      return;
    }
    default:
      ui::draw_card(p, r, selected);
      p.rect(r.x + 2, r.y + 12, 5, r.h - 15, base, 0.55f);
      p.text(r.x + 16, r.y + 10, m.info.name, 0.5f, usable ? th.text : 0x787C88FFu, Align::Left, 0.55f);
      if (type_name) ui::draw_type_tag(p, r.x + 16, r.y + 37, 50, type_name, base, 0.55f);
      p.text(r.x + 90, r.y + 39, "PP", 0.4f, 0x8088A0FFu, Align::Left, 0.55f);
      p.text(r.x + r.w - 10, r.y + 38, pp, 0.5f, low ? 0xF8E038FFu : th.text, Align::Right, 0.55f);
      return;
  }
}

// What the move under the cursor does: Kanto Classic and Unova Sleek always tell.
void BattleScreen::draw_move_info(ui::Painter& p, const battle::Move& m) const {
  const ui::Theme& th = ui::theme();
  char line[96], pw[8] = "-", ac[8] = "-";
  if (m.info.power > 1) std::snprintf(pw, sizeof pw, "%u", m.info.power);
  if (m.info.accuracy) std::snprintf(ac, sizeof ac, "%u", m.info.accuracy);
  const char* kind = kCategory[m.info.category < 3 ? m.info.category : 2];
  switch (th.look) {
    case ui::Look::JohtoTouch:
      std::snprintf(line, sizeof line, "%s   Power %s   Accuracy %s", kind, pw, ac);
      ui::draw_slot(p, R(8, 168, 305, 18), 6, 0x101828FFu, 0x5870A0FFu, 0.5f);
      p.text(kW / 2, 171, line, 0.4f, 0xF8F8F8FFu, Align::Center, 0.55f);
      return;
    case ui::Look::KantoClassic: {
      std::snprintf(line, sizeof line, "%s  Power %s  Acc. %s", kind, pw, ac);
      p.text_ds(18, 175, line, 0.5f, 0xF8F8F8FFu, 0x102838FFu, Align::Left, 0.55f);
      static constexpr int kWide = 40;
      char text[3][kWide];
      const int n = ui::wrap_text(p, m.info.description, 0.4f, 206, &text[0][0], kWide, 3);
      for (int i = 0; i < n; ++i) p.text(18, 191 + 12.0f * i, text[i], 0.4f, 0xC8E0F0FFu, Align::Left, 0.55f);
      return;
    }
    default:
      p.text(20, 182, m.info.name, 0.5f, th.accent, Align::Left, 0.55f);
      std::snprintf(line, sizeof line, "POW %s  ACC %s", pw, ac);
      p.text(20, 200, line, 0.4f, 0xC8CCD8FFu, Align::Left, 0.55f);
      p.text(20, 213, kind, 0.4f, 0xC8CCD8FFu, Align::Left, 0.55f);
      return;
  }
}

void BattleScreen::fight_panel(ui::Ui& ui, const BattleSession::Request& r) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  battle::Battle& b = s_->battle();
  battle::Battler& me = b.battlers[r.idx];
  const bool plain = th.look == ui::Look::FusionLab;
  if (th.look == ui::Look::KantoClassic) ui::draw_bar_title(p, "Choose a move");
  if (th.look == ui::Look::UnovaSleek) ui::draw_corner_title(p, "Moves", 150);
  for (int i = 0; i < 4; ++i) {
    const Rect rr = move_rect(i);
    if (i >= me.move_count || !me.moves[i].exists()) {
      if (th.look == ui::Look::JohtoTouch) ui::draw_slot(p, rr, 12, 0, 0x5870A0FFu, 0.5f);
      else ui::draw_panel(p, rr, false, 0.5f);
      p.text(rr.cx(), rr.cy() - 7, "-", 0.5f, th.dim, Align::Center);
      continue;
    }
    const battle::Move& m = me.moves[i];
    const bool usable = b.can_choose_move(r.idx, i, false);
    // A move that can't be chosen still takes a tap: the engine then shows
    // upstream's reason ("There's no PP left for this move!").
    const uint32_t tc = m.type() >= 0 ? ui::type_colour(data_->type_hash(static_cast<uint8_t>(m.type()))) : th.edge;
    if (!plain) {
      ui::Style g;
      g.ghost = true;
      const ui::Id id = static_cast<ui::Id>(kMove0 + i);
      const bool hit = ui.button(id, rr, "", g);
      draw_move(p, m, rr, usable, ui.focused() == id);
      if (hit) return s_->reply(i);
      continue;
    }
    if (th.pixel) {
      // Mock a2: the tile is a capsule in the move's type colour.
      ui::Style g;
      g.ghost = true;
      const ui::Id id = static_cast<ui::Id>(kMove0 + i);
      const bool hit = ui.button(id, rr, "", g);
      const uint32_t base = usable ? tc : 0x98A8ACFFu;
      ui::draw_capsule(p, rr, base, ui.focused() == id, false, 0.5f);
      const uint32_t sh = ui::px::shade(base, 0.45);
      p.text_ds(rr.cx(), rr.y + 12, m.info.name, 0.55f, 0xFFFFFFFFu, sh, Align::Center, 0.56f);
      if (m.type() >= 0) {
        const int16_t py = static_cast<int16_t>(rr.y + rr.h - 24);
        ui::draw_capsule(p, {static_cast<int16_t>(rr.x + 10), py, 60, 14}, ui::px::shade(base, 0.8), false, true, 0.55f);
        p.text_ds(rr.x + 40, py + 1, data_->type_name(static_cast<uint8_t>(m.type())), 0.38f, 0xFFFFFFFFu, sh,
                  Align::Center, 0.56f);
      }
      char pp[24];
      std::snprintf(pp, sizeof pp, "PP %d/%d", m.pp, m.total_pp);
      const bool low = m.total_pp > 0 && m.pp * 4 <= m.total_pp;
      p.text_ds(rr.x + rr.w - 10, rr.y + rr.h - 23, pp, 0.45f, low ? 0xFFD040FFu : 0xFFFFFFFFu, sh, Align::Right, 0.56f);
      if (hit) return s_->reply(i);
      continue;
    }
    const bool hit = ui.button(static_cast<ui::Id>(kMove0 + i), rr, "");
    p.rect(rr.x, rr.y, 6, rr.h, usable ? tc : th.edge, 0.55f);
    p.text(rr.x + 14, rr.y + 10, m.info.name, 0.55f, usable ? th.text : th.dim, Align::Left, 0.55f);
    if (m.type() >= 0) {
      p.rect(rr.x + 14, rr.y + 34, 56, 16, usable ? tc : th.edge, 0.55f);
      p.text(rr.x + 42, rr.y + 35, data_->type_name(static_cast<uint8_t>(m.type())), 0.42f, 0xFFFFFFFF,
             Align::Center, 0.56f);
    }
    char pp[24];
    std::snprintf(pp, sizeof pp, "PP %d/%d", m.pp, m.total_pp);
    const bool low = m.total_pp > 0 && m.pp * 4 <= m.total_pp;
    p.text(rr.x + rr.w - 8, rr.y + 56, pp, 0.45f, low ? th.danger : th.dim, Align::Right, 0.55f);
    if (hit) return s_->reply(i);
  }
  // Back, Shift and Info, which only two of the styles need.
  Rect back_at = R(8, 200, 100, 34), shift_at = R(114, 200, 92, 34), info_at = R(212, 200, 100, 34);
  bool always = false;  // the panel under the moves tells about the one under the cursor
  switch (th.look) {
    case ui::Look::JohtoTouch: back_at = R(8, 191, 97, 41), shift_at = R(112, 191, 97, 41), info_at = R(216, 191, 97, 41); break;
    case ui::Look::KantoClassic:
      ui::draw_card(p, {8, 168, 225, 67}, false, 0x285068FFu);
      back_at = R(236, r.can_shift ? 203 : 184, 77, 32), shift_at = R(236, 168, 77, 32), always = true;
      break;
    case ui::Look::UnovaSleek:
      ui::draw_card(p, {8, 172, 305, 59}, false);
      back_at = R(232, 184, 71, 35), shift_at = R(154, 184, 71, 35), always = true;
      break;
    default: break;
  }
  if (always) {
    int slot = ui.focused() - kMove0;
    if (slot < 0 || slot >= me.move_count) slot = info_slot_ < me.move_count ? info_slot_ : 0;
    info_slot_ = slot;
    if (slot < me.move_count) draw_move_info(p, me.moves[slot]);
  }
  ui::Style back;
  back.glyph = "B";
  if (th.look == ui::Look::UnovaSleek) back.colour = 0x606470FFu;
  if (ui.button(kBackId, back_at, "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    return s_->reply(-1);
  }
  // Triple battles: change places with the one in the middle.
  if (r.can_shift && ui.button(kShiftId, shift_at, "Shift")) return s_->reply(-3);
  if (always) return;
  ui::Style info;
  info.glyph = "Y";
  if (ui.button(kInfoId, info_at, info_ ? "Hide info" : "Info", info) || ui.act(Act::Aux)) {
    ui.consume();
    info_ = !info_;
  }
  if (info_) {
    int slot = ui.focused() - kMove0;
    if (slot < 0 || slot >= me.move_count) slot = 0;
    if (slot < me.move_count && !plain) {
      draw_move_info(p, me.moves[slot]);
    } else if (slot < me.move_count) {
      const battle::Move& m = me.moves[slot];
      char line[96], pw[8] = "-", ac[8] = "-";
      if (m.info.power > 1) std::snprintf(pw, sizeof pw, "%u", m.info.power);
      if (m.info.accuracy) std::snprintf(ac, sizeof ac, "%u", m.info.accuracy);
      std::snprintf(line, sizeof line, "%s  Power %s  Acc. %s", kCategory[m.info.category < 3 ? m.info.category : 2], pw,
                    ac);
      p.rect(0, 176, kW, 20, th.panel_hi, 0.6f);
      p.text(kW / 2, 178, line, 0.45f, th.text, Align::Center, 0.61f);
    }
  }
}

void BattleScreen::target_panel(ui::Ui& ui, const BattleSession::Request& r) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  battle::Battle& b = s_->battle();
  ui::ground_text(p, kW / 2, 6, "Which one?", 0.5f, th.accent, Align::Center);
  for (int i = 0; i < battle::kMaxBattlers; ++i) {
    const int size = b.side_size[i & 1];
    if (i / 2 >= size) continue;
    const battle::Battler& bt = b.battlers[i];
    const Rect rr = target_rect(i, size);
    if (!(r.targets >> i & 1)) {  // still there to show who stands where
      ui::draw_panel(p, rr, false, 0.3f);
      p.text(rr.cx(), rr.cy() - 7, bt.pokemon && !bt.fainted() ? bt.name : "-", 0.42f, th.dim, Align::Center, 0.35f);
      continue;
    }
    const ui::Id id = static_cast<ui::Id>(kTarget0 + i);
    ui::Style st;
    if (th.pixel) st.colour = is_mine(i) ? 0x4888D8FFu : 0xE85858FFu;
    if (ui.button(id, rr, bt.name, st)) return s_->reply(i);
    if (ui.focused() == id) pointed_ = i;
  }
  ui::Style back;
  back.glyph = "B";
  if (ui.button(kBackId, R(8, 200, 100, 34), "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    return s_->reply(-1);
  }
}

void BattleScreen::party_panel(ui::Ui& ui, const BattleSession::Request& r) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  battle::Battle& b = s_->battle();
  const int n = b.team_start[0][1];  // the player's own, not a partner's
  for (int i = 0; i < n && i < 6; ++i) {
    const mon::Pokemon& pk = b.party_of(r.idx)[i];
    if (!pk.exists()) continue;
    const Rect rr = member_rect(i);
    const bool active = b.find_battler(i, r.idx) != nullptr;
    const bool hit = ui.button(static_cast<ui::Id>(kMember0 + i), rr, "", mon_card_style());
    if (th.look != ui::Look::FusionLab) {
      draw_mon_card(p, *data_, pk, rr, sprites_, !pk.able());
      if (active) p.text(rr.x + rr.w - 9, rr.y + 6, "in battle", 0.4f, th.plate_dim, Align::Right, 0.56f);
      if (hit) return s_->reply(i);
      continue;
    }
    mon::Species sp;
    mon::compose(*data_, pk.body, pk.head, &sp);
    char line[48];
    std::snprintf(line, sizeof line, "%s", mon::display_name(pk, sp));
    p.text(rr.x + 8, rr.y + 6, line, 0.5f, pk.able() ? th.text : th.dim, Align::Left, 0.55f);
    std::snprintf(line, sizeof line, "Lv. %d%s", pk.level, active ? "  (in battle)" : "");
    p.text(rr.x + 8, rr.y + 24, line, 0.42f, th.dim, Align::Left, 0.55f);
    const int total = pk.stats[mon::kHp];
    const float w = 96.0f * (total > 0 ? static_cast<float>(pk.hp) / total : 0.0f);
    p.rect(rr.x + 8, rr.y + 42, 96, 6, 0x303030FF, 0.55f);
    p.rect(rr.x + 8, rr.y + 42, w, 6, hp_colour(pk.hp, total), 0.56f);
    std::snprintf(line, sizeof line, "%d/%d", pk.hp, total);
    p.text(rr.x + rr.w - 6, rr.y + 37, line, 0.4f, th.text, Align::Right, 0.55f);
    if (hit) return s_->reply(i);
  }
  if (r.can_cancel) {
    ui::Style back;
    back.glyph = "B";
    if (ui.button(kBackId, R(8, 200, 100, 34), "Back", back) || ui.act(Act::Cancel)) {
      ui.consume();
      return s_->reply(-1);
    }
  } else {
    ui::ground_text(p, kW / 2, 210, "Choose a Pok\xC3\xA9mon to send out.", 0.45f, th.dim, Align::Center);
  }
  if (r.prompt) ui::ground_text(p, kW / 2 + 52, 210, r.prompt, 0.4f, th.dim, Align::Center);
}

void BattleScreen::choice_panel(ui::Ui& ui, const BattleSession::Request& r) {
  const int n = r.option_count;
  for (int i = 0; i < n; ++i) {
    const int h = n <= 2 ? 64 : r.cancel_value == n ? 38 : 44;
    const int y = r.cancel_value == n && n > 2 ? 12 : 40;
    if (ui.button(static_cast<ui::Id>(kOption0 + i), R(8, y + i * (h + 8), 304, h), r.options[i]))
      return s_->reply(i);
  }
  if (r.cancel_value == n) {  // no option of its own to go back with
    ui::Style back;
    back.glyph = "B";
    if (ui.button(kBackId, R(8, 200, 100, 34), "Back", back)) return s_->reply(n);
  }
  if (r.cancel_value >= 0 && ui.act(Act::Cancel)) {
    ui.consume();
    s_->reply(r.cancel_value);
  }
}

void BattleScreen::bag_panel(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  // A quick throw answers the Bag at once.
  if (pending_quick_) {
    const uint32_t b = pending_quick_;
    pending_quick_ = 0;
    return s_->reply_item(b, 1);
  }
  static const char* const kPockets[] = {"HP/PP", "Status", "Battle items", "Pok\xC3\xA9 Balls"};
  ui::ground_text(p, 12, 8, item_n_ ? kPockets[page_pocket_[page_]] : "Bag", 0.55f, th.accent);
  if (item_n_ == 0) ui::ground_text(p, kW / 2, 90, "You have nothing to use here.", 0.5f, th.dim, Align::Center);
  const int first = item_n_ ? page_first_[page_] : 0;
  const int last = page_ + 1 < page_n_ ? page_first_[page_ + 1] : item_n_;
  for (int i = 0; i < last - first; ++i) {
    const uint32_t item = items_[first + i];
    const Rect rr = R(8 + (i & 1) * 156, 34 + (i >> 1) * 40, 148, 34);
    char label[48];
    std::snprintf(label, sizeof label, "%s x%d", peer_->item_name(item), peer_->quantity(item));
    if (ui.button(static_cast<ui::Id>(kItem0 + i), rr, label)) {
      if (battle::battle_item_pocket(item) == battle::ItemPocket::Balls) last_ball_ = item;
      return s_->reply_item(item, 1);
    }
  }
  if (page_n_ > 1) {
    char label[32];
    std::snprintf(label, sizeof label, "%d / %d", page_ + 1, page_n_);
    ui::ground_text(p, 308, 10, label, 0.42f, th.dim, Align::Right);
    int step = 0;
    ui::Style prev, next;
    prev.glyph = "L";
    next.glyph = "R";
    if (ui.button(kPrevId, R(120, 200, 92, 34), "Previous", prev) || ui.act(Act::PrevPage)) step = -1;
    if (ui.button(kNextId, R(220, 200, 92, 34), "Next", next) || ui.act(Act::NextPage)) step = 1;
    if (step) {
      ui.consume();
      page_ = (page_ + step + page_n_) % page_n_;
      ui.focus(kItem0);
      return;
    }
  }
  ui::Style back;
  back.glyph = "B";
  if (ui.button(kBackId, R(8, 200, 100, 34), "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    return s_->reply(-1);
  }
}

void BattleScreen::confirm_panel(ui::Ui& ui) {
  if (ui.button(kYesId, R(8, 72, 148, 96), "Yes")) return s_->reply(1);
  if (ui.button(kNoId, R(164, 72, 148, 96), "No") || ui.act(Act::Cancel)) {
    ui.consume();
    return s_->reply(0);
  }
}

void BattleScreen::forget_panel(ui::Ui& ui, const BattleSession::Request& r) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  ui::ground_text(p, kW / 2, 6, "Forget which move?", 0.5f, th.accent, Align::Center);
  const mon::Pokemon* pk = r.pokemon;
  for (int i = 0; i < 5; ++i) {
    const int move = i < 4 ? (pk ? pk->moves[i] : mon::kNone16) : r.new_move;
    mon::MoveInfo mi;
    const char* name = move != mon::kNone16 && move >= 0 && data_->move(static_cast<uint16_t>(move), &mi) ? mi.name : "-";
    char label[64];
    if (i == 4) std::snprintf(label, sizeof label, "Don't learn %s", name);
    else std::snprintf(label, sizeof label, "%s", name);
    const Rect rr = i < 4 ? R(8 + (i & 1) * 156, 28 + (i >> 1) * 56, 148, 50) : R(8, 146, 304, 40);
    if (ui.button(static_cast<ui::Id>(kForget0 + i), rr, label)) return s_->reply(i < 4 ? i : -1);
  }
  if (ui.act(Act::Cancel)) {
    ui.consume();
    s_->reply(-1);
  }
}

// --- top screen ------------------------------------------------------------------

void BattleScreen::wrap_message(ui::Painter& p, const char* text) {
  if (std::strcmp(text, wrapped_) == 0) return;
  std::snprintf(wrapped_, sizeof wrapped_, "%s", text);
  line_n_ = ui::wrap_text(p, text, 0.55f, kTopW - 28, &lines_[0][0], kLineChars, kLines);
}

void BattleScreen::hp_box(ui::Painter& p, int idx) const {
  const battle::Battler& b = s_->battle().battlers[idx];
  const int size = s_->battle().side_size[idx & 1];
  const Rect r = hp_rect(idx, size);
  if (ui::theme().look != ui::Look::FusionLab) return hp_box_styled(p, idx, r);
  if (ui::theme().pixel) return hp_box_pixel(p, idx, r);
  const bool player = is_mine(idx), big = size <= 1, low = size == 3;
  const int gender = b.pokemon ? b.display_pokemon()->gender : 2;
  const float x = r.x, y = r.y, w = r.w, h = big ? (player ? 52.0f : 40.0f) : r.h;
  const float bar = low ? 17 : big ? 25 : 22, name = low ? 0.42f : 0.5f, top = low ? 1 : big ? 4 : 2;
  p.rect(x, y, w, h, 0xF8F8E8F0, 0.6f);
  p.outline(x, y, w, h, 2, pointed_ == idx ? 0xE04030FF : 0x404858FF, 0.61f);
  p.text(x + 8, y + top, b.name, name, 0x303030FF, Align::Left, 0.62f);
  char lv[16];
  std::snprintf(lv, sizeof lv, "Lv.%d", b.level);
  p.text(x + w - 8, y + top, lv, low ? 0.4f : 0.45f, 0x303030FF, Align::Right, 0.62f);
  if (gender == 0 || gender == 1)
    p.text(x + w - 52, y + top, gender == 0 ? "\xE2\x99\x82" : "\xE2\x99\x80", low ? 0.4f : 0.45f,
           gender == 0 ? 0x3060E0FF : 0xE04060FF, Align::Right, 0.62f);
  const int hp = shown_hp(idx);
  const float bw = player && !big ? 72 : big ? 112 : 104;
  p.text(x + 8, y + bar - 4, "HP", 0.4f, 0xE0A020FF, Align::Left, 0.62f);
  p.rect(x + 32, y + bar, bw, 7, 0x484848FF, 0.62f);
  p.rect(x + 32, y + bar, b.totalhp > 0 ? bw * hp / b.totalhp : 0, 7, hp_colour(hp, b.totalhp), 0.63f);
  const char* tag = status_tag(b.status);
  if (tag) {
    // Beside the bar; in place of "HP" where the numbers are there.
    const float tx = player && !big ? x + 3 : x + w - 34;
    p.rect(tx, y + bar - 3, 28, 13, 0xA05050FF, 0.625f);
    p.text(tx + 14, y + bar - 3, tag, 0.38f, 0xFFFFFFFF, Align::Center, 0.63f);
  }
  if (player) {
    char hpt[24];
    std::snprintf(hpt, sizeof hpt, "%d/%d", hp, b.totalhp);
    if (big) p.text(x + 32 + bw, y + 34, hpt, 0.45f, 0x303030FF, Align::Right, 0.62f);
    else p.text(x + w - 8, y + bar - 4, hpt, 0.42f, 0x303030FF, Align::Right, 0.62f);
  }
}

// The other styles' plates, with the same text at the same places (D-132).
void BattleScreen::hp_box_styled(ui::Painter& p, int idx, Rect r) const {
  const battle::Battler& b = s_->battle().battlers[idx];
  const int size = s_->battle().side_size[idx & 1];
  const bool player = is_mine(idx), big = size <= 1, low = size == 3;
  const bool sleek = ui::theme().look == ui::Look::UnovaSleek;
  const int gender = b.pokemon ? b.display_pokemon()->gender : 2;
  const uint32_t ink = sleek ? 0xF8F8F8FFu : 0x404040FFu, shadow = sleek ? 0 : 0xD8D8C0FFu;
  ui::draw_hp_plate(p, r, player, big, pointed_ == idx, 0.61f);
  const float small = 0.4f;
  const int x = r.x, y = r.y, w = r.w, top = low ? 1 : 3;
  p.text_ds(x + 8, y + top, b.name, low ? 0.42f : 0.5f, ink, shadow, Align::Left, 0.62f);
  char line[24];
  std::snprintf(line, sizeof line, "Lv%d", b.level);
  p.text(x + w - 8, y + top + 1, line, small, sleek ? 0xC8CCD8FFu : ink, Align::Right, 0.62f);
  if (gender == 0 || gender == 1)
    p.text(x + w - 42, y + top, gender == 0 ? "\xE2\x99\x82" : "\xE2\x99\x80", 0.45f,
           gender == 0 ? (sleek ? 0x78A8F8FFu : 0x4888F8FFu) : sleek ? 0xF87878FFu : 0xF85848FFu, Align::Right, 0.62f);
  const int hp = shown_hp(idx);
  const bool beside = player && !big;  // next to others the player's HP is told beside a shorter bar
  const char* tag = status_tag(b.status);
  const int bx = x + (sleek && !tag ? 8 : 52), by = y + (low ? 17 : 20);
  const int bw = beside ? (x + w - 58) - bx : (x + w - 10) - bx;
  ui::draw_hp_bar(p, bx, by, bw, hp, b.totalhp, 0.62f);
  if (tag) ui::draw_type_tag(p, x + 6, low ? by - 4 : by - 3, 28, tag, 0xA05AB0FFu, 0.625f);
  if (!player) return;
  std::snprintf(line, sizeof line, "%d/%d", hp, b.totalhp);
  if (big) p.text_ds(x + w - 10, by + 8, line, 0.5f, ink, shadow, Align::Right, 0.62f);
  else p.text(x + w - 8, by - 4, line, small, ink, Align::Right, 0.62f);
}

// Fusion Lab databox (mock a1): a dark glossy plate, white text with shadow.
void BattleScreen::hp_box_pixel(ui::Painter& p, int idx, Rect r) const {
  const battle::Battler& b = s_->battle().battlers[idx];
  const int size = s_->battle().side_size[idx & 1];
  const bool player = is_mine(idx), big = size <= 1, low = size == 3;
  const int gender = b.pokemon ? b.display_pokemon()->gender : 2;
  const int x = r.x, y = r.y, w = r.w;
  constexpr uint32_t kInk = 0xF8F8F8FFu, kShadow = 0x283038FFu;
  ui::draw_capsule(p, r, pointed_ == idx ? 0xB84848FFu : 0x404C58FFu, pointed_ == idx, false, 0.61f);
  const int top = low ? 1 : 3;
  const float small = low ? 0.4f : 0.45f;
  p.text_ds(x + 8, y + top, b.name, low ? 0.42f : 0.5f, kInk, kShadow, Align::Left, 0.62f);
  char lv[16];
  std::snprintf(lv, sizeof lv, "Lv%d", b.level);
  p.text_ds(x + w - 8, y + top, lv, small, kInk, kShadow, Align::Right, 0.62f);
  if (gender == 0 || gender == 1)
    p.text_ds(x + w - 44, y + top, gender == 0 ? "\xE2\x99\x82" : "\xE2\x99\x80", small,
              gender == 0 ? 0x78A8F8FFu : 0xF888A0FFu, kShadow, Align::Right, 0.62f);
  const int hp = shown_hp(idx);
  // Next to others the player's HP is told beside a shorter bar.
  const bool beside = player && !big;
  const int bw = beside ? 72 : 120, bx = beside ? x + 38 : x + w - 10 - bw, by = y + (low ? 15 : 20);
  if (!status_tag(b.status)) p.text_ds(bx - 18, by - 3, "HP", 0.4f, 0xF8C048FFu, kShadow, Align::Left, 0.62f);
  p.rect(bx - 1, by - 1, bw + 2, 7, 0x202830FFu, 0.62f);
  p.rect(bx, by, bw, 5, 0x506070FFu, 0.62f);
  const int fill = b.totalhp > 0 ? bw * hp / b.totalhp : 0;
  const uint32_t c = hp_colour(hp, b.totalhp);
  p.rect(bx, by, fill, 5, c, 0.63f);
  p.rect(bx, by, fill, 1, ui::px::shade(c, 1.25), 0.635f);
  if (const char* tag = status_tag(b.status)) {
    p.rect(x + 8, by - 2, 26, 11, 0xA05050FFu, 0.62f);
    p.text(x + 21, by - 3, tag, 0.38f, 0xFFFFFFFFu, Align::Center, 0.63f);
  }
  if (player) {
    char hpt[24];
    std::snprintf(hpt, sizeof hpt, "%d/%d", hp, b.totalhp);
    if (big) p.text_ds(bx + bw, by + 9, hpt, 0.45f, kInk, kShadow, Align::Right, 0.62f);
    else p.text_ds(x + w - 8, by - 4, hpt, 0.42f, kInk, kShadow, Align::Right, 0.62f);
  }
}

// Fusion Lab backdrop: hand-made sky, tree line, grass and two oval bases.
void BattleScreen::backdrop_pixel(ui::Painter& p) const {
  p.rect(0, 0, kTopW, 40, 0x88C0E8FFu, 0.5f);
  p.rect(0, 40, kTopW, 24, 0x98CCF0FFu, 0.5f);
  p.rect(0, 64, kTopW, 8, 0xA8D8F4FFu, 0.5f);
  // Tree line: rounded crowns from 8 px columns of stepped heights.
  static const int8_t kCrown[10] = {0, 2, 3, 3, 2, 0, 1, 2, 2, 1};
  for (int x = 0; x < kTopW; x += 4) {
    const int t = kCrown[(x / 4) % 10];
    p.rect(x, 66 - t, 4, 12 + t, 0x3A7848FFu, 0.505f);
    p.rect(x, 66 - t, 4, 1, 0x58985AFFu, 0.506f);
  }
  p.rect(0, 78, kTopW, 4, 0x2E6440FFu, 0.505f);
  // Grass with mowing stripes.
  p.rect(0, 82, kTopW, 158, 0x88C460FFu, 0.5f);
  for (int y = 90; y < 240; y += 12) p.rect(0, y, kTopW, 4, 0x80BC58FFu, 0.505f);
  const uint64_t far = 0xBA5E0001ull, near = 0xBA5E0002ull;
  if (!p.has_pixmap(far)) p.put_pixmap(far, ui::px::oval(144, 28, 0x70A848FFu));
  if (!p.has_pixmap(near)) p.put_pixmap(near, ui::px::oval(176, 32, 0x70A848FFu));
  p.pixmap(far, 232, 94, 0.51f);
  p.pixmap(near, 8, 166, 0.51f);
}

// Giovanni's three birds and Mt. Silver's three share one picture, and only the
// middle one shows it (BattleSpriteLoader). -1 = not one of them, 1 = the middle.
int BattleScreen::trio_part(int battler) const {
  constexpr int kFirst = mon::kTripleBase + 20;  // birdBoss left
  const battle::Battle& b = s_->battle();
  if (is_mine(battler) || b.side_size[1] < 2 || !b.battlers[battler].pokemon) return -1;
  const int body = b.battlers[battler].pokemon->body;
  return body >= kFirst && body < kFirst + 6 ? (body - kFirst) % 3 : -1;
}

void BattleScreen::draw_effect(ui::Painter&) {
  const BattleSession::View& v = s_->view();
  for (battle::FxSprite s : fx_.sprites()) {
    int handle = -1;
    if (s.battler >= 0) {
      const battle::Battler& bt = s_->battle().battlers[s.battler];
      if (!v.visible[s.battler] || !bt.pokemon || !sprites_ || trio_part(s.battler) % 2 == 0) continue;
      const mon::Pokemon* shown = bt.display_pokemon();
      handle = sprites_->battler_in_hat(shown->body, shown->head, shown->sprite, shown->shiny, shown->hat);
      if (handle < 0) continue;
      if (is_mine(s.battler)) s.mirror = !s.mirror;  // it faces the foe
    }
    art_->sprite(s, handle);
  }
}

void BattleScreen::draw_ball(ui::Painter& p, const BallThrow::Pose& pose) const {
  draw_poke_ball(p, throw_.ball(), pose.x, pose.y, pose.turn, pose.open, 0.638f);
}

void BattleScreen::draw_top(ui::Painter& p) {
  if (!s_) return;
  battle::Battle& b = s_->battle();
  const BattleSession::View& v = s_->view();
  const BattleSession::Request& r = s_->request();
  // The game's background, or a plain one of our own where the packs lack it.
  if (art_ && art_->backdrop()) {
  } else if (ui::theme().pixel) {
    backdrop_pixel(p);
  } else {
    p.rect(0, 0, kTopW, 240, 0x88B8E0FF, 0.5f);
    p.rect(0, 120, kTopW, 120, 0x90C070FF, 0.5f);
    p.rect(232, 100, 144, 18, 0x709850FF, 0.51f);
    p.rect(16, 186, 160, 20, 0x709850FF, 0.51f);
  }

  if (fx_.playing()) art_->plane(fx_.back());
  const bool anim = r.kind == Req::Anim;
  // The thrown ball, which stays on the ground once it holds the Pokémon.
  const bool thrown = throw_.ball() && ((anim && r.anim == Anim::Throw) || throw_.caught());
  const BallThrow::Pose ball = thrown ? throw_.at(anim && r.anim == Anim::Throw ? frame_ : throw_.frames()) : BallThrow::Pose{};
  // Whoever stands further back first.
  static constexpr int kBackToFront[battle::kMaxBattlers] = {5, 3, 1, 0, 2, 4};
  for (int idx : kBackToFront) {
    const battle::Battler& bt = b.battlers[idx];
    bool visible = v.visible[idx] && bt.pokemon;
    // Rows of the sprite shown above its base: send-out rises out of the
    // ground, recall and faint sink into it. A reveal at 1x, never a zoom.
    int rows = 96;
    int acts = r.target;  // whose animation moves this picture
    const int part = trio_part(idx);
    if (part == 0 || part == 2) continue;
    if (part == 1) {  // it stands until the last of the three goes down
      int left = 0;
      visible = false;
      for (int i = 1; i < battle::kMaxBattlers; i += 2) {
        if (trio_part(i) < 0 || !v.visible[i]) continue;
        visible = bt.pokemon != nullptr;
        left += !(anim && r.anim == Anim::Faint && r.target == i);
      }
      if (anim && r.anim == Anim::Faint) acts = left ? -1 : idx;
    }
    if (anim && acts == idx) {
      const int n = anim_frames(r, bt.totalhp);
      const float t = static_cast<float>(frame_ < n ? frame_ : n) / n;
      switch (r.anim) {
        case Anim::SendOut: rows = static_cast<int>(96.0f * t + 0.5f); break;
        case Anim::Recall:
        case Anim::Faint: rows = static_cast<int>(96.0f * (1.0f - t) + 0.5f); break;
        case Anim::Hp:
          if (r.hit >= 0 && frame_ < kFlashFrames && frame_ % 12 < 6) visible = false;
          break;
        default: break;
      }
    }
    if (fx_.takes_part(idx)) continue;  // draw_effect has it
    if (!visible || !bt.pokemon || !sprites_) continue;
    const mon::Pokemon* shown = bt.display_pokemon();
    const int h = sprites_->battler_in_hat(shown->body, shown->head, shown->sprite, shown->shiny, shown->hat);
    if (h < 0) continue;
    if (rows <= 0) continue;
    // The player's side is the front sprite mirrored (IF has no back sprites).
    const bool mine = is_mine(idx);
    const battle::FxPoint at = stands_at(idx);
    const float x = at.x - 48, base = at.y;
    if (thrown && idx == throw_at_ && ball.window < 96) {
      draw_in_circle(p, h, x, base - 96, ball.window, mine, 0.55f);
      continue;
    }
    if (rows >= 96) p.battler(h, x, base - 96, 1.0f, mine, 0.55f);
    else p.battler_part(h, x, base - rows, 0, 0, 96, rows, mine, 0.55f);
  }
  if (fx_.playing()) {
    draw_effect(p);
    art_->plane(fx_.front());
  }
  for (int i = 0; i < battle::kMaxBattlers; ++i) {
    if (!b.battlers[i].pokemon || !(v.visible[i] || (anim && r.target == i && r.anim != Anim::Intro))) continue;
    hp_box(p, i);
    // The stars sit on the outer edge of the box, as in the game.
    const uint8_t shiny = b.battlers[i].display_pokemon()->shiny;
    const int size = b.side_size[i & 1];
    const Rect box = hp_rect(i, size);
    const float x = is_mine(i) ? box.x + 7 - shiny_stars_width(shiny) : box.x + box.w - 6;
    const float y = size > 1 ? box.y + (box.h - 11) / 2 : box.y + (is_mine(i) ? 32 : 22);
    draw_shiny_stars(p, shiny, x, y, 0.637f);
  }
  if (thrown && ball.ball) draw_ball(p, ball);  // it flies in front of the HP boxes
  // Ability banner.
  if (v.splash >= 0 && v.splash < battle::kMaxBattlers) {
    const battle::Battler& bt = b.battlers[v.splash];
    const int size = b.side_size[v.splash & 1];
    const Rect box = hp_rect(v.splash, size);
    // Alone on its side: under the box, or over it. Otherwise over its own row.
    const float x = box.x, y = size > 1 ? box.y + (box.h - 22) / 2 : is_mine(v.splash) ? 124.0f : 60.0f;
    char line[64];
    std::snprintf(line, sizeof line, "%s's %s", bt.name, bt.ability_name());
    p.rect(x, y, 176, 22, 0x303850E8, 0.64f);
    p.text(x + 88, y + 3, line, 0.45f, 0xFFFFFFFF, Align::Center, 0.65f);
  }
  // Message line.
  const char* text = s_->text();
  char prompt[64];
  if (r.kind == Req::Command || r.kind == Req::Fight || r.kind == Req::Target) {
    if (b.safari) std::snprintf(prompt, sizeof prompt, "What will %s throw?", b.player_name);
    else std::snprintf(prompt, sizeof prompt, "What will %s do?", b.battlers[r.idx].name);
    text = prompt;
  }
  if (text && *text && r.kind != Req::Done) {
    wrap_message(p, text);
    if (ui::theme().pixel) {
      // The same box as the overworld's, or the style's own for battles.
      const ui::Ink ink = ui::draw_message(p, {4, 186, 392, 52}, true, 0.7f);
      for (int i = 0; i < line_n_; ++i)
        p.text_ds(14, 195 + 16.0f * i, lines_[i], 0.55f, ink.text, ink.shadow, Align::Left, 0.72f);
    } else {
      p.rect(0, 186, kTopW, 54, 0x202838F0, 0.7f);
      p.outline(2, 188, kTopW - 4, 50, 2, 0xE0E0E0FF, 0.71f);
      for (int i = 0; i < line_n_; ++i) p.text(12, 192 + 15.0f * i, lines_[i], 0.55f, 0xFFFFFFFF, Align::Left, 0.72f);
    }
  }
  // Fades: in at the start, out at the end.
  int fade = 0;
  if (anim && r.anim == Anim::Intro) fade = 255 - 255 * (frame_ < 40 ? frame_ : 40) / 40;
  if (r.kind == Req::Done) fade = 255 * (outro_ < kOutroFrames ? outro_ : kOutroFrames) / kOutroFrames;
  if (fade > 0) p.rect(0, 0, kTopW, 240, static_cast<uint32_t>(fade), 0.9f);
}

}  // namespace pif::screens
