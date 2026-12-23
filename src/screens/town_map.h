#pragma once
#include <cstdint>

#include "ui/screen.h"
#include "world/game_state.h"
#include "world/town_map.h"

// The town map (BetterRegionMap.rb): the game's own map at half size on the
// bottom screen, 8 pixels a square, with the place's name on the top screen.
// View: drag it, tap a place or move the cursor. Fly: the towns the player has
// been to are marked; the D-pad goes to the next one that way, L/R through
// them all, and A or a second tap picks one.
namespace pif::screens {

class TownMapScreen : public ui::Screen {
 public:
  enum class Mode : uint8_t { View, Fly };
  enum : ui::Id { kBackId = 1, kGoId };
  static constexpr int kCell = 8;
  static constexpr int kMapW = 410, kMapH = 314;  // Graphics/Pictures/map/map at half size

  // Once, before the first open; both outlive the screen.
  void init(const world::TownMap* map, const world::GameState* gs) { map_ = map, gs_ = gs; }
  bool ready() const { return map_ && gs_ && map_->count() > 0; }
  void open(Mode mode, const char* title);

  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  void draw_top(ui::Painter& p) override;

  // Fly: the place picked once the screen has closed; false if none was.
  bool chosen(world::TownMap::Place* out) const { return map_ && map_->get(chosen_, out); }
  int cursor_x() const { return cx_; }
  int cursor_y() const { return cy_; }
  // Where a square's top left corner is on the bottom screen.
  int screen_x(int cx) const { return view_x() + cx * kCell - pan_x_; }
  int screen_y(int cy) const { return view_y() + cy * kCell - pan_y_; }

 private:
  static constexpr int kViewW = 320, kViewH = 204;
  bool can_land(const world::TownMap::Place& p) const { return p.map > 0 && gs_->been_to(p.map); }
  int spot_at(int x, int y) const;  // where Fly lands on a square, or -1
  void move_to(int x, int y);
  void step(int dx, int dy);
  void cycle(int by);
  void clamp_pan();
  void draw_map(ui::Painter& p);
  // A 1x piece of a marker, cut off at the map's visible part.
  void marker(ui::Painter& p, uint32_t name, int x, int y, int w, int h, int frame, float depth);
  int left() const { return johto_ ? 0 : kKantoX; }
  int width() const { return kMapW - left(); }
  int height() const { return sevii_ ? kMapH : kSeviiY; }
  int view_w() const { return width() < kViewW ? width() : kViewW; }
  int view_h() const { return height() < kViewH ? height() : kViewH; }
  int view_x() const { return (kViewW - view_w()) / 2; }
  int view_y() const { return (kViewH - view_h()) / 2; }

  // What the game hides until the player has been to Johto or the Sevii Islands.
  static constexpr int kKantoX = 176, kSeviiY = 160;

  const world::TownMap* map_ = nullptr;
  const world::GameState* gs_ = nullptr;
  Mode mode_ = Mode::View;
  const char* title_ = "";
  int cx_ = 0, cy_ = 0;
  int pan_x_ = 0, pan_y_ = 0;    // the map's pixel in the view's corner
  int chosen_ = -1;
  bool johto_ = false, sevii_ = false;
  bool dragging_ = false;
  int drag_x_ = 0, drag_y_ = 0;  // pan + touch when the drag began
  int repeat_ = 0;
  uint32_t frame_ = 0;
};

}  // namespace pif::screens
