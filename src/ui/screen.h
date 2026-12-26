#pragma once
#include <cstdint>

#include "mon/hat.h"
#include "ui/ui.h"

// Bottom-screen screens and their stack (docs/TOUCH_UI.md 7.5).
namespace pif::ui {

// Push: the stack pushes next() on top (a drill-down: party -> summary).
enum class Result : uint8_t { Stay, Pop, Push };

class Screen {
 public:
  virtual ~Screen() = default;
  virtual void enter(Ui&) {}
  // Draws the bottom screen through ui and handles its input.
  virtual Result update(Ui& ui) = 0;
  // The inspector on the top screen, drawn after the scene.
  virtual void draw_top(Painter&) {}
  virtual bool pauses_world() const { return true; }
  virtual Screen* next() { return nullptr; }
};

// Battler textures for screens: the app's sprite cache on the 3DS, a stub in
// tests. Returns a handle for Painter::battler, or -1.
class SpriteSource {
 public:
  virtual ~SpriteSource() = default;
  // pick: which of its drawings (mon::SpritePack), 0 = the main one.
  // shiny: Pokemon::shiny (mon/shiny.h).
  virtual int battler(uint16_t body, uint16_t head, uint8_t pick = 0, uint8_t shiny = 0) = 0;
  // The same wearing a hat. Small icons go without, as in the game.
  virtual int battler_in_hat(uint16_t body, uint16_t head, uint8_t pick, uint8_t shiny, const mon::Hat&) {
    return battler(body, head, pick, shiny);
  }
  // Whether battler() can answer without reading the SD card.
  virtual bool loaded(uint16_t, uint16_t, uint8_t pick = 0, uint8_t shiny = 0) {
    (void)pick, (void)shiny;
    return true;
  }
  // The opaque area of a loaded handle's 96x96 sprite.
  virtual Rect bounds(int) { return Rect{0, 0, 96, 96}; }
  // The sprite's artist (the game's Sprite Credits list), or nullptr.
  virtual const char* author(uint16_t, uint16_t, uint8_t pick = 0) {
    (void)pick;
    return nullptr;
  }
  // The picks other than 0, up to max of them; returns how many there are.
  virtual int alternates(uint16_t, uint16_t, uint8_t*, int) { return 0; }
};

class BottomStack {
 public:
  static constexpr int kMax = 6;
  bool push(Screen* s, Ui& ui) {
    if (n_ >= kMax || !s) return false;
    if (n_ > 0) focus_[n_ - 1] = ui.focused();  // given back when s pops
    stack_[n_++] = s;
    s->enter(ui);
    return true;
  }
  void pop() {
    if (n_ > 0) --n_;
  }
  Screen* top() const { return n_ ? stack_[n_ - 1] : nullptr; }
  bool empty() const { return n_ == 0; }
  int size() const { return n_; }
  // Runs the top screen; pops it when it is done.
  void update(Ui& ui) {
    if (Screen* s = top()) {
      const Result r = s->update(ui);
      if (r == Result::Pop) {
        pop();
        if (n_ > 0) ui.focus(focus_[n_ - 1]);
      } else if (r == Result::Push) push(s->next(), ui);
    }
  }

 private:
  Screen* stack_[kMax] = {};
  Id focus_[kMax] = {};
  int n_ = 0;
};

}  // namespace pif::ui
