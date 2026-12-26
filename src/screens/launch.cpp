#include "screens/launch.h"

#include <cstdio>
#include <cstring>

#include "ui/theme.h"
#include "world/randomizer.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

namespace {
constexpr int kSpritePx = 96;  // battlers are 96 x 96 (mon::kSpritePx)
// Top screen: a dark field with a floor band under the fusions.
// Fusion Lab (mock a5) uses a slate blue field instead of the night one.
uint32_t sky() { return ui::theme().pixel ? 0x34527AFFu : 0x0E1428FFu; }
uint32_t sky_band() { return ui::theme().pixel ? 0x3A5A84FFu : 0x141C36FFu; }
uint32_t floor_col() { return ui::theme().pixel ? 0x2C4668FFu : 0x1A2444FFu; }
constexpr uint32_t kCreditShadow = 0x1C2C44FFu;
uint32_t floor_edge() { return ui::theme().pixel ? 0x6A8CB4FFu : 0x2A3866FFu; }

void copy(char* dst, size_t cap, const char* src) { std::snprintf(dst, cap, "%s", src ? src : ""); }
}  // namespace

// ---------------------------------------------------------------------------
// Slots

void SlotInfo::fill(const world::GameState& gs, const char* where) {
  const SaveSummary s = SaveSummary::of(gs, where);
  state = State::Ok;
  copy(player, sizeof player, s.player);
  copy(location, sizeof location, s.location);
  badges = s.badges;
  owned = s.owned;
  party = s.party;
  seconds = s.seconds;
  mode = world::game_mode_name(world::game_mode(gs));
  difficulty = gs.shown_difficulty();
  new_game_plus = gs.new_game_plus;
  problem[0] = 0;
}

SaveSummary SlotInfo::summary() const {
  SaveSummary s;
  s.player = player;
  s.location = location;
  s.badges = badges;
  s.owned = owned;
  s.party = party;
  s.seconds = seconds;
  return s;
}

// ---------------------------------------------------------------------------
// Fusion showcase

void FusionShowcase::init(ui::SpriteSource* sprites, int max_species, uint32_t seed, bool need_artist) {
  sprites_ = sprites;
  max_species_ = max_species > 1 ? max_species : 151;
  rng_ = seed ? seed : 0x9E3779B9u;
  need_artist_ = need_artist;
  frame_ = reveal_ = 0;
  for (int i = 0; i < kCount; ++i) ok_[i] = false;
}

uint32_t FusionShowcase::next_rand() {
  rng_ ^= rng_ << 13;
  rng_ ^= rng_ >> 17;
  rng_ ^= rng_ << 5;
  return rng_;
}

bool FusionShowcase::pick(int n) {
  if (!sprites_) return false;
  // A few tries a frame: the pack only has the species in scope, and the
  // credits want a custom sprite (one with an artist).
  for (int tries = 0; tries < 6; ++tries) {
    const auto body = static_cast<uint16_t>(1 + next_rand() % static_cast<uint32_t>(max_species_));
    const auto head = static_cast<uint16_t>(1 + next_rand() % static_cast<uint32_t>(max_species_));
    if (body == head) continue;
    if (need_artist_ && !sprites_->author(body, head)) continue;
    if (sprites_->battler(body, head) < 0) continue;
    body_[n] = body;
    head_[n] = head;
    ok_[n] = true;
    return true;
  }
  return false;
}

void FusionShowcase::tick(int period) {
  ++frame_;
  bool fresh = false;
  for (int i = 0; i < kCount; ++i)
    if (!ok_[i]) fresh |= pick(i);
  if (frame_ >= period) {
    frame_ = 0;
    for (int i = 0; i < kCount; ++i) ok_[i] = false;
    for (int i = 0; i < kCount; ++i) pick(i);
    fresh = true;
  }
  if (fresh) reveal_ = 0;
  if (reveal_ < kSpritePx) reveal_ += 4;
}

bool FusionShowcase::current(int n, uint16_t* body, uint16_t* head) const {
  if (n < 0 || n >= kCount || !ok_[n]) return false;
  *body = body_[n];
  *head = head_[n];
  return true;
}

void FusionShowcase::draw(ui::Painter& p, int n, int x, int y, bool mirror, float depth) const {
  if (n < 0 || n >= kCount || !ok_[n] || !sprites_) return;
  const int h = sprites_->battler(body_[n], head_[n]);
  if (h < 0) return;
  // A reveal from the top, at 1x, as the send-out (D-060): never a zoom.
  const int rows = reveal_ < kSpritePx ? reveal_ : kSpritePx;
  p.battler_part(h, static_cast<float>(x), static_cast<float>(y), 0, 0, kSpritePx, rows, mirror, depth);
}

void draw_title_top(ui::Painter& p, const FusionShowcase& show, int frame) {
  p.rect(0, 0, 400, 240, sky(), 0.1f);
  // Slow bands drifting down the sky, whole pixels only.
  const int drift = (frame / 4) % 48;
  for (int y = -48 + drift; y < 176; y += 48) p.rect(0, static_cast<float>(y), 400, 16, sky_band(), 0.12f);
  p.rect(0, 200, 400, 40, floor_col(), 0.14f);
  p.rect(0, 200, 400, 2, floor_edge(), 0.15f);
  show.draw(p, 0, 12, 128, true, 0.3f);
  show.draw(p, 1, 292, 128, false, 0.3f);
  int w = 0, h = 0;
  if (p.picture_size(ui::Picture::TitleLogo, &w, &h)) {
    p.picture(ui::Picture::TitleLogo, static_cast<float>((400 - w) / 2), static_cast<float>(8 + (168 - h) / 2), 0.5f);
  } else {
    p.text(200, 70, "Pok\xC3\xA9mon Infinite Fusion", 0.9f, ui::theme().accent, Align::Center, 0.5f);
  }
}

// ---------------------------------------------------------------------------
// Slot list

void SlotScreen::open(SlotInfo* slots, LaunchHost* host, const FusionShowcase* show, const char* note) {
  slots_ = slots;
  host_ = host;
  show_ = show;
  copy(note_, sizeof note_, note);
  deleting_ = false;
  ask_ = Ask::None;
  choice_ = Choice::None;
  slot_ = 0;
  msg_.clear();
}

void SlotScreen::enter(ui::Ui& ui) { ui.focus(kSlot0); }

void SlotScreen::draw_card(ui::Painter& p, int i, ui::Rect r) const {
  const ui::Theme& th = ui::theme();
  const SlotInfo& s = slots_[i];
  char line[80];
  std::snprintf(line, sizeof line, "Slot %d", i + 1);
  const float x = r.x + 10, v = r.x + r.w - 10;
  p.text(x, r.y + 5, line, 0.42f, th.dim, Align::Left, 0.56f);
  if (s.state == SlotInfo::State::Empty) {
    p.text(r.x + r.w / 2.0f, r.y + 20, "Empty - New Game", 0.5f, deleting_ ? th.dim : th.text,
           Align::Center, 0.56f);
    return;
  }
  if (s.state == SlotInfo::State::Damaged) {
    p.text(r.x + r.w / 2.0f, r.y + 18, "Damaged save", 0.5f, th.danger, Align::Center, 0.56f);
    p.text(r.x + r.w / 2.0f, r.y + 35, s.problem, 0.38f, th.dim, Align::Center, 0.56f);
    return;
  }
  p.text(x + 52, r.y + 4, s.player, 0.5f, th.text, Align::Left, 0.56f);
  std::snprintf(line, sizeof line, "%u:%02u", static_cast<unsigned>(s.seconds / 3600),
                static_cast<unsigned>(s.seconds / 60 % 60));
  p.text(v, r.y + 5, line, 0.45f, th.text, Align::Right, 0.56f);
  p.text(x, r.y + 22, s.location, 0.42f, th.accent, Align::Left, 0.56f);
  std::snprintf(line, sizeof line, "%s, %s", s.mode, s.difficulty);
  p.text(v, r.y + 22, line, 0.42f, th.dim, Align::Right, 0.56f);
  std::snprintf(line, sizeof line, "Badges %d   Pok\xC3\xA9" "dex %d   Party %d%s", s.badges, s.owned, s.party,
                s.from_backup ? "   (backup)" : "");
  p.text(x, r.y + 37, line, 0.38f, th.dim, Align::Left, 0.56f);
}

ui::Result SlotScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  ++frame_;
  ui::draw_ground(p, {0, 0, 320, 240});
  if (msg_.active()) {
    msg_.update(ui);
    return ui::Result::Stay;
  }
  if (ask_ != Ask::None) {
    const SlotInfo& s = slots_[ask_slot_];
    char line[96];
    if (ask_ == Ask::Delete) {
      std::snprintf(line, sizeof line, "Delete Slot %d?", ask_slot_ + 1);
      p.text(160, 20, line, 0.6f, th.text, Align::Center);
      if (s.state == SlotInfo::State::Ok) {
        draw_save_card(p, s.summary(), rect_of(8, 46, 304, 120));
      }
      p.text(160, 172, "This can't be undone.", 0.45f, th.danger, Align::Center);
    } else {
      std::snprintf(line, sizeof line, "Slot %d can't be read.", ask_slot_ + 1);
      p.text(160, 40, line, 0.55f, th.text, Align::Center);
      p.text(160, 68, s.problem, 0.42f, th.dim, Align::Center);
      p.text(160, 104, "Start a new game here? The damaged", 0.45f, th.text, Align::Center);
      p.text(160, 124, "save is replaced when you next save.", 0.45f, th.text, Align::Center);
    }
    ui::Style no;
    no.glyph = "B";
    if (ui.button(kConfirmNo, rect_of(8, 200, 148, 32), "Cancel", no) || ui.act(Act::Cancel)) {
      ui.consume();
      ask_ = Ask::None;
      ui.focus(static_cast<ui::Id>(kSlot0 + ask_slot_));
      return ui::Result::Stay;
    }
    ui::Style yes;
    yes.primary = true;
    if (ui.button(kConfirmYes, rect_of(164, 200, 148, 32), ask_ == Ask::Delete ? "Delete" : "New Game", yes)) {
      const int i = ask_slot_;
      if (ask_ == Ask::Replace) {
        choice_ = Choice::NewGame;
        slot_ = i;
        return ui::Result::Pop;
      }
      ask_ = Ask::None;
      deleting_ = false;
      const bool ok = host_ && host_->delete_slot(i);
      if (ok) {
        slots_[i] = SlotInfo();
        std::snprintf(line, sizeof line, "Slot %d was deleted.", i + 1);
      } else {
        std::snprintf(line, sizeof line, "Slot %d could not be deleted. The SD card may be write-protected.", i + 1);
      }
      msg_.show(line);
      ui.focus(static_cast<ui::Id>(kSlot0 + i));
    }
    return ui::Result::Stay;
  }

  ui::ground_text(p, 8, 5, deleting_ ? "Delete which save?" : "Choose a save", 0.5f, deleting_ ? th.danger : th.accent);
  if (note_[0] && !deleting_) ui::ground_text(p, 312, 7, note_, 0.38f, th.dim, Align::Right);
  for (int i = 0; i < world::kSaveSlots; ++i) {
    const ui::Rect r = card_rect(i);
    ui::Style st;
    st.disabled = deleting_ && slots_[i].state == SlotInfo::State::Empty;
    const bool hit = ui.button(static_cast<ui::Id>(kSlot0 + i), r, "", st);
    if (deleting_ && !st.disabled) p.outline(r.x, r.y, r.w, r.h, 1, th.danger, 0.55f);
    draw_card(p, i, r);
    if (!hit) continue;
    const SlotInfo& s = slots_[i];
    if (deleting_) {
      ask_ = Ask::Delete;
      ask_slot_ = i;
      ui.focus(kConfirmNo);
    } else if (s.state == SlotInfo::State::Damaged) {
      ask_ = Ask::Replace;
      ask_slot_ = i;
      ui.focus(kConfirmNo);
    } else {
      choice_ = s.state == SlotInfo::State::Ok ? Choice::Continue : Choice::NewGame;
      slot_ = i;
      return ui::Result::Pop;
    }
  }
  ui::Style back;
  back.glyph = "B";
  if (ui.button(kBackId, rect_of(8, 204, 148, 30), deleting_ ? "Done" : "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    if (deleting_) {
      deleting_ = false;
      return ui::Result::Stay;
    }
    return ui::Result::Pop;
  }
  bool any = false;
  for (int i = 0; i < world::kSaveSlots; ++i) any |= slots_[i].state != SlotInfo::State::Empty;
  ui::Style del;
  del.disabled = !any || deleting_;
  del.glyph = "X";
  if (ui.button(kDeleteId, rect_of(164, 204, 148, 30), "Delete a save", del) ||
      (any && !deleting_ && ui.act(Act::Alt))) {
    ui.consume();
    deleting_ = true;
  }
  return ui::Result::Stay;
}

void SlotScreen::draw_top(ui::Painter& p) {
  if (show_) draw_title_top(p, *show_, frame_);
}

// ---------------------------------------------------------------------------
// Credits

const char* const kFallbackGameCredits =
    "Pok\xC3\xA9mon Infinite Fusion\n"
    "By Chardub (Frogzilla)\n"
    "and the Infinite Fusion team\n"
    "\n"
    "Re-export the packs to see the\n"
    "game's full credits here.\n";

const char* const kPortCredits =
    "\n"
    "\n"
    "Pok\xC3\xA9mon Infinite Fusion for New 3DS\n"
    "(this port)\n"
    "\n"
    "A fan port of the game above. Every map,\n"
    "sprite, sound and line of dialogue comes\n"
    "from your own copy of Infinite Fusion and\n"
    "belongs to the people credited above.\n"
    "\n"
    "Port:\n"
    "Clamshell Labs\n"
    "Code written with Claude (Anthropic)\n"
    "\n"
    "Title logo and HOME Menu banner logo:\n"
    "ItzBadBones (SteamGridDB)\n"
    "\n"
    "HOME Menu icon art:\n"
    "ItzBadBones (SteamGridDB)\n"
    "\n"
    "DNA Splicer 3D model:\n"
    "Clamshell Labs\n"
    "\n"
    "Built with:\n"
    "devkitPro / devkitARM<s>libctru\n"
    "citro3d<s>citro2d\n"
    "Tremor (Xiph.Org)<s>libogg (Xiph.Org)\n"
    "makerom (3DSGuy)<s>bannertool\n"
    "\n"
    "Game rules ported from:\n"
    "Pok\xC3\xA9mon Essentials<s>RPG Maker XP\n"
    "\n"
    "Tested on:\n"
    "New Nintendo 3DS<s>Azahar emulator\n"
    "\n"
    "Pok\xC3\xA9mon is owned by:\n"
    "The Pok\xC3\xA9mon Company<s>Nintendo\n"
    "Creatures Inc.<s>Game Freak\n"
    "\n"
    "This port is a free, non-commercial\n"
    "fan project. It is not affiliated with\n"
    "or endorsed by any of them.\n"
    "\n"
    "Thanks for playing!\n";

void CreditsScreen::add_text(const char* s, size_t len) {
  size_t i = 0;
  while (i < len && lines_ < kMaxLines) {
    size_t j = i;
    while (j < len && s[j] != '\n') ++j;
    size_t n = j - i;
    if (n > 0 && s[i + n - 1] == '\r') --n;
    if (used_ + n + 1 > kMaxBytes) return;
    std::memcpy(text_ + used_, s + i, n);
    text_[used_ + n] = 0;
    line_[lines_++] = text_ + used_;
    used_ += n + 1;
    i = j + 1;
  }
}

void CreditsScreen::open(const char* game, size_t len, ui::SpriteSource* sprites, int max_species, uint32_t seed,
                         LaunchHost* host) {
  used_ = 0;
  lines_ = 0;
  if (game && len) add_text(game, len);
  else add_text(kFallbackGameCredits, std::strlen(kFallbackGameCredits));
  add_text(kPortCredits, std::strlen(kPortCredits));
  first_text_ = 0;
  while (first_text_ < lines_ && !line_[first_text_][0]) ++first_text_;  // the title line
  // The text rises from the bottom of the top screen, as upstream's credits.
  scroll_ = -160;
  frame_ = 0;
  last_touch_y_ = -1;
  paused_ = false;
  show_.init(sprites, max_species, seed, true);
  sprites_ = sprites;
  host_ = host;
}

void CreditsScreen::enter(ui::Ui& ui) {
  ui.focus(kPauseId);
  if (host_) host_->launch_music(LaunchHost::Music::Credits);
}

ui::Result CreditsScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  const ui::InputFrame& in = ui.input();
  ++frame_;
  show_.tick(300);
  ui::draw_ground(p, {0, 0, 320, 240});
  ui::ground_text(p, 8, 5, "Credits", 0.5f, th.accent);
  ui::ground_text(p, 312, 7, paused_ ? "Paused" : "", 0.42f, th.dim, Align::Right);

  // A custom fusion and its artist, changing as the text rolls.
  ui::draw_panel(p, {88, 30, 144, 120}, false, 0.2f);
  show_.draw(p, 0, 112, 42, false, 0.3f);
  uint16_t body = 0, head = 0;
  if (show_.current(0, &body, &head)) draw_sprite_credit(p, sprites_, body, head, 0, 160, 136, Align::Center, 0.4f);
  ui::ground_text(p, 160, 164, "Drag here or hold Up/Down to scroll", 0.4f, th.dim, Align::Center);

  // Scrolling: auto 30 px/s; the D-pad and a drag take over (and pause).
  const int max = max_scroll();
  if (in.held & ui::keys::Up) {
    scroll_ -= 3;
    paused_ = true;
  } else if (in.held & ui::keys::Down) {
    scroll_ += 3;
    paused_ = true;
  }
  const ui::Touch& t = in.touch;
  if (t.held && t.dragging && t.y < 196) {
    if (last_touch_y_ >= 0) scroll_ -= t.y - last_touch_y_;
    last_touch_y_ = t.y;
    paused_ = true;
  } else {
    last_touch_y_ = -1;
  }
  if (!paused_ && (frame_ & 1)) ++scroll_;
  if (scroll_ > max && !host_) return ui::Result::Pop;  // after the League they roll once
  if (scroll_ > max) scroll_ = -200;                    // round again from the bottom
  if (scroll_ < -200) scroll_ = -200;

  ui::Style back;
  back.glyph = "B";
  if (ui.button(kBackId, rect_of(8, 204, 148, 30), "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    if (host_) host_->launch_music(LaunchHost::Music::Title);
    return ui::Result::Pop;
  }
  ui::Style pause;
  pause.glyph = "A";
  if (ui.button(kPauseId, rect_of(164, 204, 148, 30), paused_ ? "Play" : "Pause", pause)) paused_ = !paused_;
  return ui::Result::Stay;
}

void CreditsScreen::draw_top(ui::Painter& p) {
  const ui::Theme& th = ui::theme();
  p.rect(0, 0, 400, 240, sky(), 0.1f);
  const int first = scroll_ < 0 ? 0 : scroll_ / kLineH;
  for (int i = first; i < lines_; ++i) {
    const int y = 8 + i * kLineH - scroll_;
    if (y > 240) break;
    if (y < -kLineH) continue;
    const char* s = line_[i];
    if (!s[0]) continue;
    // IF 6.9.5's credits mark headings with a <title> tag: drop the tag, keep the heading look.
    const bool titled = std::strncmp(s, "<title>", 7) == 0;
    if (titled) s += 7;
    const size_t n = std::strlen(s);
    const bool heading = titled || (n > 1 && s[n - 1] == ':');
    // Light text with a dark shadow on the slate field (dark on dark was unreadable).
    const uint32_t col = heading || i == first_text_ ? 0xF8D070FFu : 0xF8F8F8FFu;
    (void)th;
    const char* split = std::strstr(s, "<s>");
    if (split) {
      char left[96];
      const size_t ln = static_cast<size_t>(split - s) < sizeof left - 1 ? static_cast<size_t>(split - s) : sizeof left - 1;
      std::memcpy(left, s, ln);
      left[ln] = 0;
      p.text_ds(192, static_cast<float>(y), left, 0.5f, col, kCreditShadow, Align::Right, 0.5f);
      p.text_ds(208, static_cast<float>(y), split + 3, 0.5f, col, kCreditShadow, Align::Left, 0.5f);
    } else {
      p.text_ds(200, static_cast<float>(y), s, 0.5f, col, kCreditShadow, Align::Center, 0.5f);
    }
  }
  // Fade bands top and bottom, as upstream trims its text viewport.
  p.rect(0, 0, 400, 6, sky(), 0.7f);
  p.rect(0, 6, 400, 4, 0x0E142880, 0.7f);
  p.rect(0, 230, 400, 4, 0x0E142880, 0.7f);
  p.rect(0, 234, 400, 6, sky(), 0.7f);
}

// ---------------------------------------------------------------------------
// Launch screen

void LaunchScreen::open(const Setup& s) {
  s_ = s;
  menu_ = plus_ = false;
  child_ = Child::None;
  next_ = nullptr;
  choice_ = Choice::None;
  slot_ = 0;
  frame_ = 0;
  show_.init(s.sprites, s.max_species, s.seed, false);
}

void LaunchScreen::enter(ui::Ui& ui) {
  ui.focus(kStartId);
  if (s_.host) s_.host->launch_music(LaunchHost::Music::Title);
}

int LaunchScreen::continue_slot() const {
  if (!s_.slots) return -1;
  const int last = s_.last_slot;
  if (last >= 0 && last < world::kSaveSlots && s_.slots[last].state == SlotInfo::State::Ok) return last;
  for (int i = 0; i < world::kSaveSlots; ++i)
    if (s_.slots[i].state == SlotInfo::State::Ok) return i;
  return -1;
}

int LaunchScreen::first_empty_slot() const {
  if (!s_.slots) return 0;
  for (int i = 0; i < world::kSaveSlots; ++i)
    if (s_.slots[i].state == SlotInfo::State::Empty) return i;
  return -1;
}

int LaunchScreen::plus_slot() const {
  if (!s_.slots) return -1;
  auto won = [&](int i) { return s_.slots[i].state == SlotInfo::State::Ok && s_.slots[i].new_game_plus; };
  if (s_.last_slot >= 0 && s_.last_slot < world::kSaveSlots && won(s_.last_slot)) return s_.last_slot;
  for (int i = 0; i < world::kSaveSlots; ++i)
    if (won(i)) return i;
  return -1;
}

ui::Result LaunchScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  ++frame_;
  show_.tick(360);
  // Back from a child screen.
  if (child_ != Child::None) {
    const Child c = child_;
    child_ = Child::None;
    next_ = nullptr;
    if (c == Child::Options && s_.host) s_.host->options_closed(s_.options_screen->changed());
    if (c == Child::Slots && s_.slot_screen->choice() != SlotScreen::Choice::None) {
      choice_ = s_.slot_screen->choice() == SlotScreen::Choice::Continue ? Choice::Continue
                : plus_                                                                ? Choice::NewGamePlus
                                                                                       : Choice::NewGame;
      slot_ = s_.slot_screen->slot();
      return ui::Result::Pop;
    }
    ui.focus(c == Child::Options ? kOptionsId : c == Child::Credits ? kCreditsId : kSlotsId);
  }
  ui::draw_ground(p, {0, 0, 320, 240});

  if (!menu_) {
    // The title: any tap, A or START opens the menu.
    if (th.pixel) {
      if (frame_ % 60 < 45) {
        ui::draw_capsule(p, {48, 92, 224, 40}, kHintColour, false);
        ui::button_text(p, 160, 105, "Touch the screen to start", 0.55f, kHintColour, 0x083C40FFu);
      }
      ui::draw_footer(p, {0, 200, 320, 40});
      p.text_ds(160, 208, s_.version, 0.38f, th.ground_ink, th.look == ui::Look::FusionLab ? 0x083C40FFu : th.ground_shadow, Align::Center, 0.5f);
      p.text_ds(160, 222, "Fan-made port, not affiliated with Nintendo", 0.38f, th.ground_ink, th.look == ui::Look::FusionLab ? 0x083C40FFu : th.ground_shadow,
                Align::Center, 0.5f);
    } else {
      p.rect(0, 0, 320, 240, 0x0E1428FF, 0.12f);
      if (frame_ % 60 < 45)
        p.text(160, 104, "Touch the screen to start", 0.55f, th.text, Align::Center, 0.5f);
      p.text(160, 206, s_.version, 0.38f, th.dim, Align::Center, 0.5f);
      p.text(160, 222, "Fan-made port, not affiliated with Nintendo", 0.38f, th.dim, Align::Center, 0.5f);
    }
    if (const char* label = s_.host ? s_.host->update_label() : nullptr) {
      ui::Style st;
      st.colour = th.pixel ? 0x38B858FFu : 0;
      if (ui.button(kUpdateId, rect_of(8, 8, 304, 30), label, st)) {
        choice_ = Choice::Update;
        return ui::Result::Pop;
      }
    }
    const ui::InputFrame& in = ui.input();
    if ((in.touch.released && in.touch.tap) || in.act == Act::Confirm || in.act == Act::Start) {
      ui.consume();
      ui::play_ui_sound(ui::UiSound::Decision);
      menu_ = true;
      ui.focus(continue_slot() >= 0 ? kContinueId : kNewId);
    }
    return ui::Result::Stay;
  }

  const int cont = continue_slot();
  if (cont >= 0) {
    // The whole card is the Continue button.
    const ui::Rect r = rect_of(8, 8, 304, 128);
    ui::Style st;
    st.primary = false;
    if (ui.button(kContinueId, r, "", st)) {
      choice_ = Choice::Continue;
      slot_ = cont;
      return ui::Result::Pop;
    }
    draw_save_card(p, s_.slots[cont].summary(), rect_of(r.x + 4, r.y + 4, r.w - 8, r.h - 8), false);
    char line[40];
    std::snprintf(line, sizeof line, "Continue - Slot %d", cont + 1);
    p.text(r.x + r.w - 12, r.y + 10, line, 0.45f, th.pixel ? ui::theme().mark : th.text, Align::Right, 0.57f);
  }
  const int bh = th.pixel ? (cont >= 0 ? 40 : 46) : 34;
  const int y0 = cont >= 0 ? 142 : th.pixel ? 118 : 8;
  // With no save, New Game is the big button (Fusion Lab keeps its size and shows a note card).
  const int big = cont >= 0 || th.pixel ? 0 : 94;
  if (cont < 0 && th.pixel) {
    ui::draw_card(p, {8, 8, 304, 104}, false);
    p.text_ds(160, 42, "No saved game yet", 0.6f, th.text, ui::theme().shadow, Align::Center);
    p.text_ds(160, 62, "Start a New Game to begin.", 0.45f, th.dim, ui::theme().shadow, Align::Center);
  }
  ui::Style ng;
  ng.primary = cont < 0;
  ng.colour = th.pixel ? 0x38B858FFu : 0;
  // With New Game+ the first row has three buttons.
  const bool plus = plus_slot() >= 0;
  const int w3 = 98;
  const bool fresh = ui.button(kNewId, rect_of(8, y0, plus ? w3 : 148, bh + big), "New Game", ng);
  const bool again = plus && ui.button(kPlusId, rect_of(111, y0, w3, bh + big), "New Game+", ng);
  if (fresh || again) {
    plus_ = again;
    const int empty = first_empty_slot();
    if (empty >= 0) {
      choice_ = again ? Choice::NewGamePlus : Choice::NewGame;
      slot_ = empty;
      return ui::Result::Pop;
    }
    s_.slot_screen->open(s_.slots, s_.host, &show_, "All slots are in use: delete one first");
    child_ = Child::Slots;
    next_ = s_.slot_screen;
    return ui::Result::Push;
  }
  ui::Style blue, grey, purple;
  if (th.pixel) {
    blue.colour = 0x4888D8FFu;
    grey.colour = 0x687880FFu;
    purple.colour = 0x9060C0FFu;
  }
  if (ui.button(kSlotsId, plus ? rect_of(214, y0, w3, bh + big) : rect_of(164, y0, 148, bh + big), "Save slots", blue)) {
    plus_ = false;
    s_.slot_screen->open(s_.slots, s_.host, &show_, "");
    child_ = Child::Slots;
    next_ = s_.slot_screen;
    return ui::Result::Push;
  }
  const int y1 = y0 + bh + 6 + big;
  if (ui.button(kOptionsId, rect_of(8, y1, 148, bh), "Options", grey)) {
    s_.options_screen->open(s_.options);
    child_ = Child::Options;
    next_ = s_.options_screen;
    return ui::Result::Push;
  }
  if (ui.button(kCreditsId, rect_of(164, y1, 148, bh), "Credits", purple)) {
    s_.credits_screen->open(s_.credits, s_.credits_len, s_.sprites, s_.max_species, s_.seed ^ 0xA5A5u, s_.host);
    child_ = Child::Credits;
    next_ = s_.credits_screen;
    return ui::Result::Push;
  }
  char foot[48];
  std::snprintf(foot, sizeof foot, "%d save slots   B: title screen", world::kSaveSlots);
  if (!th.pixel) p.text(160, 224, foot, 0.38f, th.dim, Align::Center, 0.5f);
  if (ui.act(Act::Cancel)) {
    ui.consume();
    menu_ = false;
    ui.focus(kStartId);
  }
  return ui::Result::Stay;
}

void LaunchScreen::draw_top(ui::Painter& p) { draw_title_top(p, show_, frame_); }

}  // namespace pif::screens
