#include "screens/trade.h"

#include <cstdio>

#include "mon/balls.h"
#include "screens/ball_throw.h"
#include "screens/common.h"
#include "ui/theme.h"

namespace pif::screens {

namespace {
constexpr int kTopW = 400, kPicture = 96;
constexpr float kMidX = kTopW / 2, kMonTop = 72;  // it stands on y = 168
constexpr float kBallHigh = 28, kGone = -16, kGround = 156;
// Sending: a moment, into the ball, a pause, off the top.
constexpr int kOpen = 21, kSwallow = 24, kShut = kOpen + kSwallow + 3, kLeave = kShut + 30, kFly = 18;
// Receiving: the fall and three bounces, a pause, out of the ball.
constexpr int kFall = 12, kBounces = 3, kBounce[kBounces] = {24, 18, 12}, kHigh[kBounces] = {25, 12, 6};
constexpr int kRest = kFall + 24 + 18 + 12, kBurst = kRest + 45, kHold = 45;
}  // namespace

const int TradeScreen::kSendFrames = kLeave + kFly + 15;
const int TradeScreen::kReceiveFrames = kBurst + kSwallow + kHold;

TradeScreen::Pose TradeScreen::sending(int f) {
  Pose p;
  p.ball = true;
  p.ball_y = f < kLeave ? kBallHigh : kBallHigh + (kGone - kBallHigh) * static_cast<float>(f - kLeave) / kFly;
  p.open = f >= kOpen && f < kShut;
  const int in = f < kOpen ? 0 : f - kOpen;
  p.window = in >= kSwallow ? 0 : kPicture - kPicture * in / kSwallow;
  p.mon_y = kMonTop + (kBallHigh - kPicture / 2 - kMonTop) * static_cast<float>(in) / kSwallow;
  return p;
}

TradeScreen::Pose TradeScreen::receiving(int f) {
  Pose p;
  p.ball = f < kBurst + 15;
  p.ball_y = kGround;
  if (f < kFall) {
    const float t = static_cast<float>(f) / kFall;
    p.ball_y = kGone + (kGround - kGone) * t * t;
  } else {
    int from = kFall;
    for (int i = 0; i < kBounces; from += kBounce[i++])
      if (f < from + kBounce[i]) {
        const float t = static_cast<float>(f - from) / static_cast<float>(kBounce[i]);
        p.ball_y = kGround - static_cast<float>(kHigh[i]) * 4 * t * (1 - t);
        break;
      }
  }
  p.open = f >= kBurst;
  const int out = f < kBurst ? 0 : f - kBurst < kSwallow ? f - kBurst : kSwallow;
  p.window = kPicture * out / kSwallow;
  const float ball = kGround - kPicture / 2;
  p.mon_y = ball + (kMonTop - ball) * static_cast<float>(out) / kSwallow;
  return p;
}

void TradeScreen::open(const mon::MonData* data, const mon::Pokemon* sent, const mon::Pokemon* got, const char* player,
                       uint32_t player_id, const char* trader, ui::SpriteSource* sprites, void (*sound)(Sound, void*),
                       void* user) {
  data_ = data;
  sent_ = sent;
  got_ = got;
  player_ = player ? player : "";
  player_id_ = player_id;
  trader_ = trader ? trader : "";
  sprites_ = sprites;
  sound_ = sound;
  user_ = user;
  frame_ = 0;
  say(Step::Intro);
  if (sound_) sound_(Sound::Start, user_);
}

void TradeScreen::say(Step step) {
  step_ = step;
  frame_ = 0;
  text_[0][0] = text_[1][0] = 0;
  mon::Species mine, theirs;
  if (!data_ || !mon::compose(*data_, sent_->body, sent_->head, &mine) ||
      !mon::compose(*data_, got_->body, got_->head, &theirs))
    return;
  const char *gone = mon::display_name(*sent_, mine), *here = mon::display_name(*got_, theirs);
  constexpr size_t n = sizeof text_[0];
  switch (step) {
    case Step::Intro:
      std::snprintf(text_[0], n, "%s", gone);
      // Whose it was before is only known for the player's own.
      std::snprintf(text_[1], n, sent_->owner_id == player_id_ ? "ID: %05u   OT: %s" : "ID: %05u",
                    static_cast<unsigned>(sent_->owner_id & 0xFFFF), player_);
      break;
    case Step::Sends:
      std::snprintf(text_[0], n, "For %s's %s,", player_, gone);
      std::snprintf(text_[1], n, "%s sends %s.", trader_, here);
      break;
    case Step::Farewell: std::snprintf(text_[0], n, "%s bids farewell to %s.", trader_, here); break;
    case Step::Got:
      std::snprintf(text_[0], n, "%s", theirs.name);
      std::snprintf(text_[1], n, "NN: %s   OT: %s", here, trader_);
      break;
    case Step::Care: std::snprintf(text_[0], n, "Take good care of %s.", here); break;
    default: break;
  }
}

ui::Result TradeScreen::update(ui::Ui& ui) {
  ui::draw_ground(ui.painter(), {0, 0, 320, 240});
  if (!data_ || !sent_ || !got_) return ui::Result::Pop;
  auto play = [&](Sound s) {
    if (sound_) sound_(s, user_);
  };
  if (step_ == Step::Send) {
    ++frame_;
    if (frame_ == kOpen) play(Sound::Recall);
    if (frame_ == kOpen + 15) play(Sound::Absorb);
    if (frame_ >= kSendFrames) say(Step::Sends);
    return ui::Result::Stay;
  }
  if (step_ == Step::Receive) {
    ++frame_;
    int land = kFall;
    for (int i = 0; i <= kBounces; land += i < kBounces ? kBounce[i] : 0, ++i)
      if (frame_ == land) play(Sound::Drop);
    if (frame_ == kBurst) play(Sound::Recall);
    if (frame_ == kBurst + kSwallow) play(Sound::Cry);
    if (frame_ >= kReceiveFrames) say(Step::Got);
    return ui::Result::Stay;
  }
  if (!tap_to_continue(ui, kContinueId, 320, 240)) return ui::Result::Stay;
  ui.consume();
  if (step_ == Step::Care) {
    play(Sound::End);
    return ui::Result::Pop;
  }
  say(static_cast<Step>(static_cast<int>(step_) + 1));
  return ui::Result::Stay;
}

void TradeScreen::draw_top(ui::Painter& p) {
  if (!sent_ || !got_) return;
  // The game's own backdrop is green light over a white floor, too narrow for this screen.
  static constexpr struct {
    int y, h;
    uint32_t colour;
  } kBands[] = {{0, 20, 0x405850FF},   {20, 20, 0x40685CFF},  {40, 20, 0x40786AFF},  {60, 20, 0x40907CFF},
                {80, 20, 0x40A48EFF},  {100, 16, 0x48BCA0FF}, {116, 12, 0x68CCB0FF}, {128, 8, 0x90DCC4FF},
                {136, 6, 0xB4E4DCFF},  {142, 4, 0xD8F0ECFF},  {146, 94, 0xF8F8F8FF}};
  for (const auto& b : kBands)
    p.rect(0, static_cast<float>(b.y), kTopW, static_cast<float>(b.h), b.colour, 0.75f);
  const bool theirs = step_ >= Step::Receive;
  const mon::Pokemon& m = theirs ? *got_ : *sent_;
  Pose pose;
  if (step_ == Step::Intro) pose.window = kPicture, pose.mon_y = kMonTop;
  else if (step_ == Step::Send) pose = sending(frame_);
  else if (step_ == Step::Receive) pose = receiving(frame_);
  else if (theirs) pose.window = kPicture, pose.mon_y = kMonTop;
  const int h = sprites_ ? sprites_->battler(mon::art_body(m), mon::art_head(m), mon::art_pick(m), mon::art_shiny(m)) : -1;
  if (h >= 0) draw_in_circle(p, h, kMidX - kPicture / 2, static_cast<float>(static_cast<int>(pose.mon_y)), pose.window, false, 0.8f);
  if (pose.ball) draw_poke_ball(p, mon::ball_at(m.ball), kMidX, pose.ball_y, 0, pose.open, 0.81f);
  if (step_ == Step::Got || step_ == Step::Care)
    draw_sprite_credit(p, sprites_, mon::art_body(m), mon::art_head(m), mon::art_pick(m), kTopW - 8, 8, ui::Align::Right, 0.8f, 0xFFFFFFFF);
  if (text_[0][0]) top_message(p, text_, text_[1][0] ? 2 : 1, 0.86f);
}

}  // namespace pif::screens
