#include "screens/town_map.h"

#include <algorithm>
#include <cstdlib>

#include "core/symbol.h"
#include "screens/common.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

namespace {
constexpr int kDefaultX = 37, kDefaultY = 7;       // KANTO_DEFAULT_POS
constexpr int kGoldenrodStation = 248;             // been_to_johto
constexpr int kOffshoreRoad = 762, kKnotIsland = 526;  // been_to_sevii
constexpr int kBeatTheLeague = 12;                 // isPostgame?
constexpr int kSnap = 20;                          // pixels a tap may miss a town by
constexpr int kRepeatWait = 16, kRepeat = 4;       // frames
}  // namespace

void TownMapScreen::open(Mode mode, const char* title) {
  mode_ = mode;
  title_ = title;
  chosen_ = -1;
  dragging_ = false;
  repeat_ = 0;
  frame_ = 0;
  if (!ready()) return;
  johto_ = gs_->been_to(kGoldenrodStation) || (gs_->town_x >= 0 && gs_->town_x * kCell < kKantoX);
  sevii_ = gs_->been_to(kOffshoreRoad) || gs_->been_to(kKnotIsland) || gs_->town_y * kCell >= kSeviiY;
  // Whoever walked there, not by train or over the sea, can go back too.
  world::TownMap::Place pl;
  for (int i = 0; map_->get(i, &pl); ++i) {
    if (!can_land(pl)) continue;
    johto_ |= pl.x * kCell < kKantoX;
    sevii_ |= pl.y * kCell >= kSeviiY;
  }
  const bool known = gs_->town_x >= 0;
  int x = known ? gs_->town_x : kDefaultX, y = known ? gs_->town_y : kDefaultY;
  if (mode_ == Mode::Fly && spot_at(x, y) < 0) {  // start on the nearest town
    int best = 1 << 30;
    const int fx = x, fy = y;
    for (int i = 0; map_->get(i, &pl); ++i) {
      const int d = (pl.x - fx) * (pl.x - fx) + (pl.y - fy) * (pl.y - fy);
      if (can_land(pl) && d < best) best = d, x = pl.x, y = pl.y;
    }
  }
  pan_x_ = x * kCell + kCell / 2 - view_w() / 2;
  pan_y_ = y * kCell + kCell / 2 - view_h() / 2;
  move_to(x, y);
}

void TownMapScreen::enter(ui::Ui& ui) { ui.focus(mode_ == Mode::Fly ? kGoId : kBackId); }

int TownMapScreen::spot_at(int x, int y) const {
  world::TownMap::Place p;
  const int i = map_->at(x, y);  // the game looks at a square's first place only
  return map_->get(i, &p) && can_land(p) ? i : -1;
}

void TownMapScreen::clamp_pan() {
  pan_x_ = std::clamp(pan_x_, left(), left() + width() - view_w());
  pan_y_ = std::clamp(pan_y_, 0, height() - view_h());
}

void TownMapScreen::move_to(int x, int y) {
  constexpr int kMargin = 24;  // kept in sight around the cursor
  cx_ = std::clamp(x, left() / kCell, kMapW / kCell - 1);
  cy_ = std::clamp(y, 0, height() / kCell - 1);
  const int px = cx_ * kCell, py = cy_ * kCell;
  pan_x_ = std::clamp(pan_x_, px + kCell + kMargin - view_w(), px - kMargin);
  pan_y_ = std::clamp(pan_y_, py + kCell + kMargin - view_h(), py - kMargin);
  clamp_pan();
}

// View: one square. Fly: the next town that way.
void TownMapScreen::step(int dx, int dy) {
  if (mode_ == Mode::View) return move_to(cx_ + dx, cy_ + dy);
  world::TownMap::Place p;
  int best = 1 << 30, x = cx_, y = cy_;
  for (int i = 0; map_->get(i, &p); ++i) {
    if (!can_land(p) || map_->at(p.x, p.y) != i) continue;
    const int along = (p.x - cx_) * dx + (p.y - cy_) * dy, aside = std::abs((p.x - cx_) * dy) + std::abs((p.y - cy_) * dx);
    if (along <= 0) continue;
    const int cost = along + 2 * aside + (aside > along ? 1000 : 0);  // straight ahead before far to the side
    if (cost < best) best = cost, x = p.x, y = p.y;
  }
  move_to(x, y);
}

// L/R go through every town in the game's order, whatever lies between them.
void TownMapScreen::cycle(int by) {
  const int n = map_->count(), from = map_->at(cx_, cy_);
  world::TownMap::Place p;
  for (int k = 1; k < n; ++k) {
    const int i = ((from + by * k) % n + n) % n;
    if (!map_->get(i, &p) || !can_land(p) || map_->at(p.x, p.y) != i) continue;
    return move_to(p.x, p.y);
  }
}

void TownMapScreen::marker(ui::Painter& p, uint32_t name, int x, int y, int w, int h, int frame, float depth) {
  const int x0 = std::max(x, view_x()), y0 = std::max(y, view_y());
  const int x1 = std::min(x + w, view_x() + view_w()), y1 = std::min(y + h, view_y() + view_h());
  if (x0 < x1 && y0 < y1)
    p.still_part(name, static_cast<float>(x0), static_cast<float>(y0), frame * w + x0 - x, y0 - y, x1 - x0, y1 - y0, depth);
}

void TownMapScreen::draw_map(ui::Painter& p) {
  constexpr float kD = 0.3f;
  const int vx = view_x(), vy = view_y(), vw = view_w(), vh = view_h();
  p.rect(static_cast<float>(vx - 2), static_cast<float>(vy - 2), static_cast<float>(vw + 4), static_cast<float>(vh + 4), 0x083C40FFu, kD);
  const uint32_t late = symbol_hash("map/map_postgame"), early = symbol_hash("map/map");
  const bool post = gs_->switch_on(kBeatTheLeague);
  if (!p.still_part(post ? late : early, static_cast<float>(vx), static_cast<float>(vy), pan_x_, pan_y_, vw, vh, kD + 0.01f))
    p.rect(static_cast<float>(vx), static_cast<float>(vy), static_cast<float>(vw), static_cast<float>(vh), 0x38A0C0FFu, kD + 0.01f);
  if (mode_ == Mode::Fly) {
    world::TownMap::Place pl;
    for (int i = 0; map_->get(i, &pl); ++i)
      if (can_land(pl)) marker(p, symbol_hash("map/mapFly"), screen_x(pl.x) - 4, screen_y(pl.y) - 4, 16, 16, frame_ / 30 & 1, kD + 0.02f);
  }
  if (gs_->town_x >= 0)
    marker(p, symbol_hash("map/location_icon"), screen_x(gs_->town_x) - 3, screen_y(gs_->town_y) - 3, 14, 14, 0, kD + 0.03f);
  marker(p, symbol_hash("mapCursor"), screen_x(cx_) - 4, screen_y(cy_) - 4, 16, 16, frame_ / 18 & 1, kD + 0.04f);
}

ui::Result TownMapScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  if (!ready()) return ui::Result::Pop;
  ++frame_;
  // Touch: drag the map, or tap a square; in Fly the nearest town to it.
  const ui::Touch& t = ui.input().touch;
  const bool on_view = t.land_x >= view_x() && t.land_x < view_x() + view_w() && t.land_y >= view_y() && t.land_y < view_y() + view_h();
  bool go = false;
  if (t.held && t.dragging && on_view) {
    if (!dragging_) {
      dragging_ = true;
      drag_x_ = pan_x_ + t.land_x;
      drag_y_ = pan_y_ + t.land_y;
    }
    pan_x_ = drag_x_ - t.x;
    pan_y_ = drag_y_ - t.y;
    clamp_pan();
  } else if (t.released) {
    if (!dragging_ && t.tap && on_view) {
      const int mx = t.land_x - view_x() + pan_x_, my = t.land_y - view_y() + pan_y_;
      int x = mx / kCell, y = my / kCell;
      if (mode_ == Mode::Fly) {
        world::TownMap::Place pl;
        int best = kSnap * kSnap + 1;
        for (int i = 0; map_->get(i, &pl); ++i) {
          const int dx = pl.x * kCell + kCell / 2 - mx, dy = pl.y * kCell + kCell / 2 - my;
          if (can_land(pl) && dx * dx + dy * dy < best) best = dx * dx + dy * dy, x = pl.x, y = pl.y;
        }
        go = x == cx_ && y == cy_ && spot_at(x, y) >= 0;
      }
      if (!go) ui::play_ui_sound(ui::UiSound::Cursor);
      move_to(x, y);
    }
    dragging_ = false;
  }
  // The D-pad and Circle Pad, repeating while held.
  const uint32_t held = ui.input().held;
  int dx = ui.act(Act::Right) - ui.act(Act::Left), dy = ui.act(Act::Down) - ui.act(Act::Up);
  if (dx || dy) {
    ui.consume();
    repeat_ = kRepeatWait;
  } else {
    dx = ((held & ui::keys::Right) != 0) - ((held & ui::keys::Left) != 0);
    dy = ((held & ui::keys::Down) != 0) - ((held & ui::keys::Up) != 0);
    if ((dx || dy) && repeat_ > 0 && --repeat_ == 0) repeat_ = mode_ == Mode::Fly ? kRepeat * 3 : kRepeat;
    else dx = dy = 0;
  }
  const int turn = mode_ == Mode::Fly ? ui.act(Act::NextPage) - ui.act(Act::PrevPage) : 0;
  if (dx || dy || turn) {
    const int x = cx_, y = cy_;
    if (turn) cycle(turn);
    else step(dx, dy);
    if (x != cx_ || y != cy_) ui::play_ui_sound(ui::UiSound::Cursor);
  }

  ui::draw_ground(p, {0, 0, 320, 240});
  draw_map(p);
  ui::draw_footer(p, {0, 204, 320, 36});
  ui::Style back;
  back.glyph = "B";
  const bool leave = ui.button(kBackId, rect_of(8, 208, 96, 28), "Back", back) || ui.act(Act::Cancel);
  world::TownMap::Place at;
  const bool place = map_->get(map_->at(cx_, cy_), &at);
  if (mode_ == Mode::Fly) {
    const int spot = spot_at(cx_, cy_);
    ui::Style s;
    s.primary = true;
    s.disabled = spot < 0;
    s.glyph = "A";
    ui.focus(kGoId);  // the D-pad is the map's
    if ((ui.button(kGoId, rect_of(216, 208, 96, 28), "Go here", s) || go) && spot >= 0) {
      ui.consume();
      chosen_ = spot;
      return ui::Result::Pop;
    }
  }
  if (place) ui::ground_text(p, mode_ == Mode::Fly ? 160 : 212, 215, at.name, 0.45f, ui::theme().text, Align::Center);
  if (leave) {
    ui.consume();
    return ui::Result::Pop;
  }
  return ui::Result::Stay;
}

void TownMapScreen::draw_top(ui::Painter& p) {
  if (!ready()) return;
  const ui::Theme& th = ui::theme();
  constexpr float kD = 0.72f;
  p.rect(0, 0, 400, 240, 0x00000070u, 0.7f);
  ui::draw_card(p, {60, 72, 280, 96}, false, ui::theme().panel, kD);
  p.text_ds(76, 84, title_, 0.45f, th.dim, ui::theme().shadow, Align::Left, kD + 0.01f);
  world::TownMap::Place at;
  const bool place = map_->get(map_->at(cx_, cy_), &at);
  p.text_ds(200, 106, place ? at.name : "---", 0.75f, th.text, ui::theme().shadow, Align::Center, kD + 0.01f);
  if (place && at.detail[0]) p.text_ds(200, 128, at.detail, 0.45f, th.dim, ui::theme().shadow, Align::Center, kD + 0.01f);
  if (cx_ == gs_->town_x && cy_ == gs_->town_y)
    p.text_ds(324, 148, "You are here", 0.45f, th.accent, ui::theme().shadow, Align::Right, kD + 0.01f);
  else if (mode_ == Mode::Fly && spot_at(cx_, cy_) < 0)
    p.text_ds(324, 148, "You can't land here", 0.45f, th.dim, ui::theme().shadow, Align::Right, kD + 0.01f);
}

}  // namespace pif::screens
