#include "screens/hatch.h"

#include <cstdio>
#include <cstdlib>

#include "mon/breeding.h"
#include "screens/common.h"
#include "ui/theme.h"

namespace pif::screens {

using ui::Align;

namespace {
constexpr int kTopW = 400;
constexpr int kSwings[4] = {1, 1, 2, 4};
}  // namespace

int HatchScreen::shake_at(int i) {
  static constexpr int kPause[4] = {12, 24, 24, 12};
  int t = kWait;
  for (int k = 0; k < i; ++k) t += kShake + kPause[k];
  return t;
}

void HatchScreen::open(const mon::MonData* data, const mon::Pokemon* p, bool new_species, ui::SpriteSource* sprites,
                       void (*sound)(Sound, void*), void* user) {
  data_ = data;
  p_ = p;
  new_species_ = new_species;
  sprites_ = sprites;
  sound_ = sound;
  user_ = user;
  step_ = Step::Huh;
  frame_ = 0;
  std::snprintf(text_, sizeof text_, "Huh?");
}

ui::Result HatchScreen::update(ui::Ui& ui) {
  ui::draw_ground(ui.painter(), {0, 0, 320, 240});
  if (!data_ || !p_) return ui::Result::Pop;
  auto play = [&](Sound s) {
    if (sound_) sound_(s, user_);
  };
  if (step_ == Step::Egg) {
    ++frame_;
    for (int i = 0; i < 4; ++i)
      if (frame_ == shake_at(i)) play(Sound::Shake);
    if (frame_ == shake_at(4)) play(Sound::Break);
    if (frame_ < shake_at(4) + 2 * kFlash + kHold) return ui::Result::Stay;
    mon::Species s;
    mon::compose(*data_, p_->body, p_->head, &s);
    std::snprintf(text_, sizeof text_, "%s hatched from the Egg!", s.name);
    step_ = Step::Hatched;
    play(Sound::Cry);
    play(Sound::Fanfare);
    return ui::Result::Stay;
  }
  if (!tap_to_continue(ui, kContinueId, 320, 240)) return ui::Result::Stay;
  ui.consume();
  if (step_ == Step::Huh) {
    step_ = Step::Egg;
    text_[0] = 0;
    play(Sound::Start);
    return ui::Result::Stay;
  }
  if (step_ == Step::Hatched && new_species_) {
    mon::Species s;
    mon::compose(*data_, p_->body, p_->head, &s);
    std::snprintf(text_, sizeof text_, "%s's data was added to the Pok\xC3\xA9" "dex.", s.name);
    step_ = Step::Dex;
    return ui::Result::Stay;
  }
  return ui::Result::Pop;
}

void HatchScreen::draw_top(ui::Painter& p) {
  if (!p_) return;
  p.rect(0, 0, kTopW, 240, 0xF8F8F8FF, 0.75f);
  const int broke = shake_at(4), x = kTopW / 2 - 96;
  const bool shell = step_ == Step::Huh || (step_ == Step::Egg && frame_ < broke + kFlash + kHold);
  if (!sprites_) return;
  if (shell) {
    int crack = -1, dx = 0;
    for (int i = 0; step_ == Step::Egg && i <= 4; ++i) {
      const int t = frame_ - shake_at(i);
      if (t < 0) continue;
      crack = i;
      dx = 0;
      if (i < 4 && t < kShake) {  // a triangle wave, 8 pixels to each side
        const int phase = t * kSwings[i] * 32 / kShake % 32;
        dx = phase < 8 ? phase : phase < 24 ? 16 - phase : phase - 32;
        dx &= ~1;  // whole pixels at 2x
      }
    }
    mon::Pokemon egg = *p_;
    egg.egg_steps = 1;
    if (const int h = sprites_->battler(mon::art_body(egg), 0); h >= 0) p.battler(h, x + dx, 0, 2.0f, false, 0.8f);
    if (crack >= 0)
      if (const int h = sprites_->battler(static_cast<uint16_t>(mon::kEggCracks + crack), 0); h >= 0)
        p.battler(h, x + dx, 0, 2.0f, false, 0.81f);
  } else {
    if (const int h = sprites_->battler(p_->body, p_->head, 0, p_->shiny); h >= 0) p.battler(h, x, 0, 2.0f, false, 0.8f);
    if (step_ != Step::Egg) draw_sprite_credit(p, sprites_, p_->body, p_->head, 0, kTopW / 2, 178, Align::Center, 0.8f);
  }
  if (step_ == Step::Egg && frame_ >= broke) {
    const int t = frame_ - broke, out = t - kFlash - kHold;
    const int a = t < kFlash ? t * 255 / kFlash : out < 0 ? 255 : 255 - out * 255 / kFlash;
    p.rect(0, 0, kTopW, 240, 0xFFFFFF00u | static_cast<uint32_t>(a < 0 ? 0 : a), 0.85f);
  }
  if (text_[0]) {
    char line[1][96];
    std::snprintf(line[0], sizeof line[0], "%s", text_);
    top_message(p, line, 1, 0.86f);
  }
}

}  // namespace pif::screens
