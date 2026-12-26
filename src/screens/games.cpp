#include "screens/games.h"

#include <cstdio>

namespace pif::screens {

using ui::Act;
using ui::Align;
using ui::Art;

namespace {
int clamp_coins(int v) { return v < 0 ? 0 : v > world::kMaxCoins ? world::kMaxCoins : v; }
}  // namespace

// ---- slot machine ----------------------------------------------------------

namespace {
constexpr int kMachineX = 72, kMachineY = 24;  // the 256x192 machine on the 400x240 screen
constexpr int kReelY = 56, kReelH = 72;
constexpr int reel_x(int i) { return 32 + 40 * i; }
constexpr int kWonFrames = 180, kLostFrames = 120;  // 3 s, 2 s
}  // namespace

void SlotMachineScreen::open(world::GameState* gs, int difficulty) {
  gs_ = gs;
  for (world::SlotReel& r : reel_) r.init(difficulty, gs->mon_rng);
  state_ = State::Coins;
  wager_ = owed_ = frame_ = 0;
  credit_ = gs->coins;
  replay_ = leaving_ = false;
  won_ = world::SlotPayout{};
  msg_.clear();
}

void SlotMachineScreen::enter(ui::Ui& ui) { ui.focus(kSpinId); }

void SlotMachineScreen::insert() {
  if (state_ != State::Coins || wager_ >= 3 || credit_ <= 0) return;
  ui::play_named_sound("SlotsCoin");
  ++wager_;
  --credit_;
}

void SlotMachineScreen::spin() {
  for (world::SlotReel& r : reel_) r.start();
  state_ = State::Spinning;
  frame_ = 0;
}

void SlotMachineScreen::stop_next() {
  ui::play_named_sound("SlotsStop");
  for (world::SlotReel& r : reel_) {
    if (!r.spinning()) continue;
    r.stop(gs_->mon_rng, replay_);
    return;
  }
}

void SlotMachineScreen::tick(bool hurry) {
  for (world::SlotReel& r : reel_) r.update();
  ++frame_;
  switch (state_) {
    case State::Coins:
      if (replay_) wager_ = 3;
      if (wager_ >= 3 || (wager_ > 0 && credit_ == 0)) spin();
      break;
    case State::Spinning:
      if (reel_[0].spinning() || reel_[1].spinning() || reel_[2].spinning()) break;
      won_ = world::slot_payout(reel_, wager_);
      owed_ = won_.coins;
      replay_ = won_.replay;
      frame_ = 0;
      state_ = owed_ > 0 || replay_ ? State::Won : State::Lost;
      if (state_ == State::Won) ui::play_named_sound(won_.bonus ? "SlotsBigWin" : "SlotsWin", true);
      break;
    case State::Won:
      if (frame_ >= kWonFrames) state_ = State::Paying, frame_ = 0;
      break;
    case State::Paying: {
      const int n = hurry || owed_ > 100 ? owed_ : owed_ > 0 ? 1 : 0;
      credit_ = clamp_coins(credit_ + n);
      owed_ -= n;
      if (owed_ > 0) frame_ = 0;
      else if (frame_ >= 30) state_ = State::Coins, wager_ = frame_ = 0;
      break;
    }
    case State::Lost:
      if (frame_ >= kLostFrames) state_ = State::Coins, wager_ = frame_ = 0;
      break;
  }
}

ui::Result SlotMachineScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  if (!gs_) return ui::Result::Pop;
  ui::draw_ground(p, {0, 0, 320, 240});
  if (msg_.active()) return msg_.update(ui) && leaving_ ? ui::Result::Pop : ui::Result::Stay;

  const bool idle = state_ == State::Coins && !replay_;
  ui::Style coin, go, quit;
  coin.disabled = !idle || wager_ >= 3 || credit_ <= 0;
  go.primary = true;
  go.glyph = "A";
  go.disabled = !(state_ == State::Spinning || state_ == State::Won || state_ == State::Paying || (idle && wager_ > 0));
  quit.glyph = "B";
  quit.disabled = !idle || wager_ > 0;
  const bool down = ui.act(Act::Down);
  if (down) ui.consume();
  const bool coin_hit = ui.button(kCoinId, rect_of(24, 28, 128, 84), "Insert a coin", coin);
  bool go_hit = ui.button(kSpinId, rect_of(168, 28, 128, 84), state_ == State::Spinning ? "Stop" : "Spin", go);
  if (!go_hit && ui.act(Act::Confirm)) {  // A works wherever the focus is
    ui.consume();
    go_hit = true;
  }
  ui::ground_text(p, 160, 124, "Down: coin (1 to 3)   A: spin, then stop each reel", 0.45f, ui::theme().dim, Align::Center);
  ui::ground_text(p, 160, 146, "1 coin: middle row   2: all rows   3: diagonals", 0.45f, ui::theme().dim, Align::Center);
  char line[48];
  std::snprintf(line, sizeof line, "Coins: %d", credit_);
  ui::ground_text(p, 304, 214, line, 0.5f, ui::theme().accent, Align::Right, 0.3f);
  const bool leave = ui.button(kQuitId, rect_of(8, 208, 96, 28), "Quit", quit) || ui.act(Act::Cancel);

  if ((down || coin_hit) && idle) insert();
  else if (go_hit && state_ == State::Spinning) stop_next();
  else if (go_hit && idle && wager_ > 0) spin();
  if (leave) {
    ui.consume();
    if (idle && wager_ == 0) return ui::Result::Pop;
  }
  tick(go_hit);
  // $Trainer.coins follows the credit, so a save or a crash keeps it right.
  gs_->coins = credit_;
  if (state_ == State::Coins && wager_ == 0 && !replay_ && (credit_ == 0 || credit_ == world::kMaxCoins)) {
    msg_.show(credit_ ? "You've got 99,999 Coins." : "You've run out of Coins. Game over!");
    leaving_ = true;
  }
  return ui::Result::Stay;
}

void SlotMachineScreen::draw_top(ui::Painter& p) {
  const auto at = [&](Art a, int x, int y, int sx, int sy, int w, int h, float d, bool mirror = false) {
    p.art(a, static_cast<float>(kMachineX + x), static_cast<float>(kMachineY + y), sx, sy, w, h, mirror, d);
  };
  p.rect(0, 0, 400, 240, 0x101018FF, 0.70f);
  at(Art::SlotBg, 0, 0, 0, 0, 256, 192, 0.80f);
  for (int i = 0; i < 3; ++i) {
    for (int k = 0; k < 4; ++k) {  // the window cuts the first and the last icon
      int y = reel_[i].offset() + k * world::SlotReel::kIcon, sy = 0, h = world::SlotReel::kIcon;
      if (y < 0) sy = -y, h += y, y = 0;
      if (y + h > kReelH) h = kReelH - y;
      if (h > 0) at(Art::SlotIcons, reel_x(i), kReelY + y, reel_[i].icon(k) * 32, sy, 32, h, 0.82f);
    }
    at(Art::SlotShade, reel_x(i), kReelY, 0, 0, 32, kReelH, 0.84f);
  }
  static constexpr struct { Art art; int y, h; } kLines[5] = {
      {Art::SlotLine1, 85, 14}, {Art::SlotLine2, 61, 14}, {Art::SlotLine2, 109, 14}, {Art::SlotLine3a, 41, 102}, {Art::SlotLine3b, 41, 102}};
  const int f = frame_;
  const bool won = state_ == State::Won;
  for (int i = 0; i < 5; ++i) {
    bool lit = wager_ >= 3 || (wager_ >= 2 && i < 3) || (wager_ >= 1 && i == 0);
    if (won) lit = won_.row[i] && f / 7 % 2 == 0;
    else if (state_ == State::Lost || state_ == State::Paying) lit = false;
    if (lit) at(kLines[i].art, 1, kLines[i].y, 0, 0, 174, kLines[i].h, 0.86f);
  }
  const auto window = [&](Art a, int frame) { at(a, 179, 48, frame * 76, 0, 76, a == Art::SlotBonus ? 52 : 104, 0.85f); };
  switch (state_) {
    case State::Coins:
      window(Art::SlotInsert, f / 24 % 2);
      if (wager_ > 0) at(Art::SlotPress, 179, 100, f / 24 % 2 * 76, 52, 76, 52, 0.86f);
      break;
    case State::Spinning: window(Art::SlotStop, f / 15 % 4); break;
    case State::Won: case State::Paying:
      window(Art::SlotWin, won ? f / 7 % 4 : 0);
      if (won && won_.bonus) window(Art::SlotBonus, won_.bonus - 1);
      break;
    case State::Lost: window(Art::SlotLose, f / 15 % 2); break;
  }
  if (won) {
    at(Art::SlotLights, 8, 16, 0, f / 7 % 4 * 13, 48, 13, 0.86f);
    at(Art::SlotLights, 120, 16, 0, f / 7 % 4 * 13, 48, 13, 0.86f, true);
  }
  for (int k = 0, c = credit_, o = owed_; k < 5; ++k, c /= 10, o /= 10) {
    at(Art::SlotDigits, 180 + 7 * (4 - k), 33, c % 10 * 7, 0, 7, 11, 0.86f);
    at(Art::SlotDigits, 219 + 7 * (4 - k), 33, o % 10 * 7, 0, 7, 11, 0.86f);
  }
}

// ---- Voltorb Flip ----------------------------------------------------------

namespace {
constexpr int kTurnFrames = 9, kSparkFrames = 12, kFuseFrames = 9, kBoomFrames = 36;
}  // namespace

void VoltorbFlipScreen::open(world::GameState* gs) {
  gs_ = gs;
  cursor_ = 0;
  memo_ = leaving_ = false;
  msg_.clear();
  then_[0] = 0;
  next_board(1);
}

void VoltorbFlipScreen::next_board(int level) {
  board_.start(level, gs_->mon_rng);
  state_ = State::Play;
  marks_ = 0;
  frame_ = 0;
  turning_ = -1;
}

void VoltorbFlipScreen::enter(ui::Ui& ui) { ui.focus(kTile0); }

void VoltorbFlipScreen::choose(int i) {
  if (board_.open(i)) return;
  if (memo_) {
    ui::play_named_sound("Voltorb Flip Mark");
    marks_ ^= 1u << i;
    return;
  }
  marks_ &= ~(1u << i);
  turning_ = i;
  frame_ = 0;
  state_ = State::Turning;
}

// The tile has turned over.
void VoltorbFlipScreen::turned() {
  const int i = turning_, value = board_.tile(i), before = board_.points();
  char line[96];
  if (!board_.flip(i)) {
    ui::play_named_sound("Voltorb Flip Explosion");
    state_ = State::Boom;
    frame_ = 0;
    return;
  }
  ui::play_named_sound(before == 0 || value > 1 ? "Voltorb Flip Point" : "Voltorb Flip Tile");
  state_ = State::Play;
  if (!board_.cleared()) return;
  ui::play_named_sound("Voltorb Flip Win", true);
  gs_->coins = clamp_coins(gs_->coins + board_.points());
  std::snprintf(line, sizeof line, "Game clear! %s received %d Coins!", gs_->player_name, board_.points());
  msg_.show(line);
  next_level_ = board_.level_after(true);
  if (next_level_ > board_.level()) std::snprintf(then_, sizeof then_, "Advanced to Game Lv. %d!", next_level_);
  board_.clear_points();
  state_ = State::Shown;
}

ui::Result VoltorbFlipScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  if (!gs_) return ui::Result::Pop;
  p.rect(0, 0, 320, 240, 0x28A068FF, 0.1f);  // the board's own green around it
  draw_board(p);
  if (msg_.active()) {
    if (msg_.update(ui, true)) {
      if (then_[0]) {
        if (next_level_ < board_.level()) ui::play_named_sound("Voltorb Flip Level Dropped");
        msg_.show(then_);
        then_[0] = 0;
      } else if (leaving_) {
        return ui::Result::Pop;
      }
    }
    return ui::Result::Stay;
  }
  ++frame_;
  switch (state_) {
    case State::Turning:
      if (frame_ >= kTurnFrames) turned();
      return ui::Result::Stay;
    case State::Boom:
      if (frame_ < kFuseFrames + kBoomFrames) return ui::Result::Stay;
      ui::play_named_sound("Voltorb Flip Game Over", true);
      msg_.show("Oh no! You get 0 Coins!");
      next_level_ = board_.level_after(false);
      if (next_level_ < board_.level()) std::snprintf(then_, sizeof then_, "Dropped to Game Lv. %d!", next_level_);
      board_.clear_points();
      state_ = State::Shown;
      return ui::Result::Stay;
    case State::Shown: {  // the whole board, until a tap or a button
      const ui::InputFrame& in = ui.input();
      if ((in.touch.released && in.touch.tap) || in.act == Act::Confirm || in.act == Act::Cancel) {
        ui.consume();
        ui::play_named_sound("Voltorb Flip Tile");
        if (gs_->coins >= world::kMaxCoins) {
          msg_.show("You've gathered 99,999 Coins. You cannot gather any more.");
          leaving_ = true;
        } else {
          next_board(next_level_);
        }
      }
      return ui::Result::Stay;
    }
    case State::Quitting: {
      const ui::Theme& th = ui::theme();
      char line[64];
      p.rect(0, 0, 320, 240, 0x000000A0, 0.85f);
      p.rect(8, 64, 304, 112, th.panel_hi, 0.86f);
      p.outline(8, 64, 304, 112, 2, th.accent, 0.87f);
      if (board_.points() == 0) std::snprintf(line, sizeof line, "You haven't found any Coins!");
      else std::snprintf(line, sizeof line, "If you quit now, you will receive %d Coin(s).", board_.points());
      p.text(160, 82, line, 0.5f, th.text, Align::Center, 0.88f);
      p.text(160, 104, "Will you quit?", 0.5f, th.text, Align::Center, 0.88f);
      const ui::InputFrame& in = ui.input();
      const ui::Rect yes = rect_of(40, 136, 104, 30), no = rect_of(176, 136, 104, 30);
      p.rect(yes.x, yes.y, yes.w, yes.h, th.primary, 0.88f);
      p.text(yes.cx(), yes.y + 7, "A  Quit", 0.5f, th.text, Align::Center, 0.89f);
      p.rect(no.x, no.y, no.w, no.h, th.pressed, 0.88f);
      p.text(no.cx(), no.y + 7, "B  Play on", 0.5f, th.text, Align::Center, 0.89f);
      const bool tap = in.touch.released && in.touch.tap;
      const bool quit = in.act == Act::Confirm || (tap && yes.contains(in.touch.x, in.touch.y));
      if (in.act == Act::Cancel || (tap && no.contains(in.touch.x, in.touch.y))) state_ = State::Play;
      ui.consume();
      if (!quit) return ui::Result::Stay;
      if (board_.points() == 0) return ui::Result::Pop;
      std::snprintf(line, sizeof line, "%s received %d Coin(s)!", gs_->player_name, board_.points());
      gs_->coins = clamp_coins(gs_->coins + board_.points());
      board_.clear_points();
      msg_.show(line);
      state_ = State::Shown;
      leaving_ = true;
      return ui::Result::Stay;
    }
    case State::Play: break;
  }

  // The cursor wraps around the board, so the D-pad is read here.
  const Act a = ui.input().act;
  int x = cursor_ % 5, y = cursor_ / 5;
  if (a == Act::Left || a == Act::Right) x = (x + (a == Act::Left ? 4 : 1)) % 5;
  if (a == Act::Up || a == Act::Down) y = (y + (a == Act::Up ? 4 : 1)) % 5;
  if (y * 5 + x != cursor_) {
    cursor_ = y * 5 + x;
    ui::play_ui_sound(ui::UiSound::Cursor);
    ui.consume();
  }
  ui::Style ghost;
  ghost.ghost = true;
  const ui::InputFrame& in = ui.input();
  const bool tap = in.touch.released && in.touch.tap;
  if ((tap && rect_of(kBoardX, kBoardY + 92, 66, 72).contains(in.touch.x, in.touch.y)) || a == Act::Aux || a == Act::Alt) {
    ui.consume();
    memo_ = !memo_;
    ui::play_ui_sound(ui::UiSound::Decision);
    return ui::Result::Stay;
  }
  if (a == Act::Cancel) {
    ui.consume();
    state_ = State::Quitting;
    return ui::Result::Stay;
  }
  if (tap && rect_of(0, 216, 80, 24).contains(in.touch.x, in.touch.y)) {
    state_ = State::Quitting;
    return ui::Result::Stay;
  }
  for (int i = 0; tap && i < world::VoltorbBoard::kTiles; ++i) {
    if (!tile_rect(i).contains(in.touch.x, in.touch.y)) continue;
    cursor_ = i;
    choose(i);
    return ui::Result::Stay;
  }
  if (a == Act::Confirm) {
    ui.consume();
    choose(cursor_);
  }
  return ui::Result::Stay;
}

void VoltorbFlipScreen::draw_number(ui::Painter& p, int x, int y, int value) const {
  for (int k = 4; k >= 0; --k, value /= 10)
    p.art(Art::FlipDigits, static_cast<float>(x + 12 * k), static_cast<float>(y), value % 10 * 12, 0, 12, 19, false, 0.55f);
}

void VoltorbFlipScreen::draw_board(ui::Painter& p) const {
  const auto at = [&](Art a, int x, int y, int sx, int sy, int w, int h, float d) {
    p.art(a, static_cast<float>(kBoardX + x), static_cast<float>(kBoardY + y), sx, sy, w, h, false, d);
  };
  constexpr uint32_t kInk = 0x3C3C3CFF, kInkShadow = 0x96BEAAFF;
  at(Art::FlipBoard, 0, 0, 0, 0, 256, 192, 0.2f);
  p.text_ds(kBoardX + 33, kBoardY + 6, "Your coins", 0.45f, kInk, kInkShadow, Align::Center, 0.55f);
  draw_number(p, kBoardX + 3, kBoardY + 22, gs_->coins);
  p.text_ds(kBoardX + 33, kBoardY + 41, "Earned", 0.45f, kInk, kInkShadow, Align::Center, 0.55f);
  draw_number(p, kBoardX + 3, kBoardY + 55, board_.points());
  char level[16];
  std::snprintf(level, sizeof level, "Level %d", board_.level());
  p.text_ds(kBoardX + 33, kBoardY + 75, level, 0.45f, kInk, kInkShadow, Align::Center, 0.55f);
  if (memo_) at(Art::FlipMemo, 5, 122, 0, 0, 54, 38, 0.25f);
  for (int i = 0; i < 5; ++i) {
    int sum, bombs;
    board_.line(true, i, &sum, &bombs);
    at(Art::FlipSmall, 236, i * 32 + 4, sum / 10 * 8, 0, 8, 8, 0.3f);
    at(Art::FlipSmall, 244, i * 32 + 4, sum % 10 * 8, 0, 8, 8, 0.3f);
    at(Art::FlipSmall, 244, i * 32 + 17, bombs * 8, 0, 8, 8, 0.3f);
    board_.line(false, i, &sum, &bombs);
    at(Art::FlipSmall, i * 32 + 76, 164, sum / 10 * 8, 0, 8, 8, 0.3f);
    at(Art::FlipSmall, i * 32 + 84, 164, sum % 10 * 8, 0, 8, 8, 0.3f);
    at(Art::FlipSmall, i * 32 + 84, 177, bombs * 8, 0, 8, 8, 0.3f);
  }
  for (int i = 0; i < world::VoltorbBoard::kTiles; ++i) {
    const int x = 64 + i % 5 * 32, y = i / 5 * 32, value = board_.tile(i);
    // tiles.png: 0..3 open, 4 the memo mark, 5 and 6 turning, 7..10 the open
    // side coming round, 11..13 the fuse.
    if (state_ == State::Turning && i == turning_) {
      const int f = frame_ / 3 > 2 ? 2 : frame_ / 3;
      at(Art::FlipTiles, x, y, (f == 2 ? 7 + value : 5 + f) * 32, 0, 32, 32, 0.4f);
    } else if (state_ == State::Boom && i == turning_ && frame_ < kFuseFrames) {
      at(Art::FlipTiles, x, y, (11 + frame_ / 3) * 32, 0, 32, 32, 0.4f);
    } else if (board_.open(i) || state_ == State::Shown) {
      at(Art::FlipTiles, x, y, value * 32, 0, 32, 32, 0.4f);
    } else if (marks_ >> i & 1) {
      at(Art::FlipTiles, x, y, 4 * 32, 0, 32, 32, 0.4f);
    }
  }
  if (turning_ >= 0) {
    const int x = 64 + turning_ % 5 * 32, y = turning_ / 5 * 32;
    if (state_ == State::Boom && frame_ >= kFuseFrames && frame_ < kFuseFrames + kBoomFrames)
      at(Art::FlipExplosion, x - 16, y - 16, (frame_ - kFuseFrames) / 6 * 64, 0, 64, 64, 0.6f);
    else if (state_ == State::Play && frame_ < kSparkFrames + kTurnFrames && frame_ >= kTurnFrames)
      at(Art::FlipSparks, x - 7, y - 8, (frame_ - kTurnFrames) / 3 * 46, 0, 46, 48, 0.6f);
  }
  if (state_ == State::Play || state_ == State::Turning)
    at(Art::FlipCursor, 64 + cursor_ % 5 * 32, cursor_ / 5 * 32, memo_ ? 32 : 0, 0, 32, 32, 0.5f);
  if (state_ == State::Shown) return p.text_ds(160, 220, "A  Next round", 0.45f, 0xFFFFFFFFu, kInk, Align::Center, 0.3f);
  p.text_ds(12, 220, "B  Quit", 0.45f, 0xFFFFFFFFu, kInk, Align::Left, 0.3f);
  p.text_ds(308, 220, memo_ ? "X  Turn tiles" : "X  Memo", 0.45f, 0xFFFFFFFFu, kInk, Align::Right, 0.3f);
}

void VoltorbFlipScreen::draw_top(ui::Painter& p) {
  p.rect(0, 0, 400, 240, 0x28A068FF, 0.7f);
  ui::draw_top_title(p, "Voltorb Flip");
  p.rect(16, 36, 368, 192, 0xF8F8F8FF, 0.75f);
  p.outline(16, 36, 368, 192, 2, 0x3C3C3CFF, 0.76f);
  static const char* const kRules[] = {
      "Turn over the tiles. Each x2 or x3 multiplies the",
      "Coins you earn. Find them all to win the round.",
      "A Voltorb ends the round and you lose those Coins.",
      "",
      "The numbers by each row and column show the sum",
      "of its tiles, and below that how many Voltorb it hides.",
      "",
      "Memo marks a tile without turning it over.",
  };
  for (int i = 0; i < 8; ++i) p.text(28, 48.0f + 20 * i, kRules[i], 0.5f, 0x3C3C3CFF, Align::Left, 0.8f);
}

}  // namespace pif::screens
