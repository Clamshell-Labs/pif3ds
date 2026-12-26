#include "screens/hall_of_fame.h"

#include <cstdio>
#include <ctime>

#include "mon/fusion.h"
#include "world/randomizer.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

namespace {
constexpr uint32_t kWhite = 0xF8F8F8FFu, kShadow = 0x101018FFu, kGold = 0xF8D070FFu;
constexpr int kStripY = 200;
constexpr int slot_x(int i) { return 20 + (i % 3) * 132; }
constexpr int slot_y(int i) { return 4 + (i / 3) * 98; }
}  // namespace

void HallOfFameScreen::open(const mon::MonData* data, const world::GameState* gs, ui::SpriteSource* sprites,
                            void (*cry)(uint32_t, void*), void* user) {
  data_ = data;
  gs_ = gs;
  sprites_ = sprites;
  cry_ = cry;
  user_ = user;
  team_ = mon::Party{};
  for (int i = 0; i < gs->party.count; ++i)
    if (!gs->party.mons[i].egg()) team_.add(gs->party.mons[i]);
  step_ = team_.count > 0 ? Step::Team : Step::Welcome;
  shown_ = frame_ = 0;
  const std::time_t now = std::time(nullptr);
  const std::tm* t = std::localtime(&now);
  if (!t || !std::strftime(date_, sizeof date_, "%Y-%m-%d", t)) date_[0] = 0;
}

ui::Result HallOfFameScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  ++frame_;
  ui::draw_ground(p, {0, 0, 320, 240});
  if (step_ == Step::Team) {
    if (frame_ == kSlide && cry_) cry_(team_.mons[shown_].species_id(data_->nb_pokemon()), user_);
    ui::ground_text(p, 160, 112, "Hall of Fame", 0.6f, th.accent, Align::Center);
    if (frame_ >= kSlide + kStay) {
      frame_ = 0;
      if (done_with_team()) step_ = Step::Welcome;
      else ++shown_;
    }
    return ui::Result::Stay;
  }
  if (step_ == Step::Record) {
    ui::draw_panel(p, rect_of(24, 16, 272, 132));
    const uint32_t s = gs_->play_seconds;
    char v[4][40];
    std::snprintf(v[0], sizeof v[0], "%s", gs_->player_name);
    std::snprintf(v[1], sizeof v[1], "%05u", static_cast<unsigned>(gs_->trainer_id & 0xFFFF));
    std::snprintf(v[2], sizeof v[2], "%02u:%02u", static_cast<unsigned>(s / 3600), static_cast<unsigned>(s / 60 % 60));
    std::snprintf(v[3], sizeof v[3], "%d", gs_->dex_owned_count());
    static const char* const kLabel[4] = {"Name", "IDNo.", "Time", "Pok\xC3\xA9" "dex"};
    for (int i = 0; i < 4; ++i) {
      p.text(40, 28.0f + i * 28, kLabel[i], 0.5f, th.dim, Align::Left, 0.56f);
      p.text(280, 28.0f + i * 28, v[i], 0.5f, th.text, Align::Right, 0.56f);
    }
  }
  ui::Style next;
  next.primary = true;
  next.glyph = "A";
  const bool pressed = ui.button(kNextId, rect_of(80, 176, 160, 40), "Continue", next);
  if (pressed && frame_ > 20) {
    if (step_ == Step::Record) return ui::Result::Pop;
    step_ = Step::Record;
    frame_ = 0;
  }
  return ui::Result::Stay;
}

void HallOfFameScreen::draw_top(ui::Painter& p) {
  // A dark hall with a gold line under the team.
  p.rect(0, 0, 400, 240, 0x283048FFu, 0.05f);
  for (int i = 0; i < 3; ++i) p.rect(static_cast<float>(slot_x(i) - 10), 0, 116, kStripY, 0x303A58FFu, 0.06f);
  p.rect(0, kStripY, 400, 40, 0x181C2CFFu, 0.7f);
  p.rect(0, kStripY, 400, 1, kGold, 0.71f);
  const int n = team_.count;
  for (int i = 0; i < n && (step_ != Step::Team || i <= shown_); ++i) {
    const mon::Pokemon& m = team_.mons[i];
    const int h = sprites_ ? sprites_->battler(m.body, m.head, m.sprite, m.shiny) : -1;
    if (h < 0) continue;
    int x = slot_x(i);
    if (step_ == Step::Team && i == shown_ && frame_ < kSlide) x += (i % 2 ? 1 : -1) * (kSlide - frame_) * 16;
    p.battler(h, static_cast<float>(x), static_cast<float>(slot_y(i)), 1.0f, false, 0.3f);
  }
  if (step_ == Step::Team) {
    if (frame_ < kSlide) return;
    const mon::Pokemon& m = team_.mons[shown_];
    mon::Species s;
    if (!mon::compose(*data_, m.body, m.head, &s)) return;
    char line[96];
    std::snprintf(line, sizeof line, "%s/%s%s", mon::display_name(m, s), s.name,
                  m.gender == 0 ? "\xE2\x99\x82" : m.gender == 1 ? "\xE2\x99\x80" : "");
    p.text_ds(200, kStripY + 4, line, 0.5f, kWhite, kShadow, Align::Center, 0.8f);
    std::snprintf(line, sizeof line, "No. %03u    Lv. %d    IDNo.%05u", static_cast<unsigned>(s.id), m.level,
                  static_cast<unsigned>(m.owner_id & 0xFFFF));
    p.text_ds(200, kStripY + 21, line, 0.5f, kWhite, kShadow, Align::Center, 0.8f);
    return;
  }
  const bool record = step_ == Step::Record;
  p.text_ds(200, kStripY + 4, record ? "League champion!" : "Welcome to the Hall of Fame!", 0.5f, kGold, kShadow,
            Align::Center, 0.8f);
  char line[64];
  std::snprintf(line, sizeof line, "%s    %s (%s)", date_,
                world::game_mode_name(world::game_mode(*gs_)), gs_->shown_difficulty());
  p.text_ds(200, kStripY + 21, record ? "Congratulations!" : line, 0.5f, kWhite, kShadow, Align::Center, 0.8f);
}

}  // namespace pif::screens
