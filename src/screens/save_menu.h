#pragma once
#include <cstddef>
#include <cstdint>

#include "screens/common.h"
#include "ui/screen.h"
#include "world/game_state.h"

// The save card (docs/TOUCH_UI.md 5.8). The start-up screens that show it
// for each save slot are in screens/launch.h (D-061).
namespace pif::screens {

// Does the writing for the save card (the app: encode + atomic write).
class SaveSink {
 public:
  virtual ~SaveSink() = default;
  virtual bool save_game() = 0;
};

// What both cards show about a game.
struct SaveSummary {
  const char* player = "";
  const char* location = "";
  int badges = 0, owned = 0, party = 0;
  uint32_t seconds = 0;
  static SaveSummary of(const world::GameState& gs, const char* location);
};

class SaveScreen : public ui::Screen {
 public:
  enum : ui::Id { kSaveId = 1, kCancelId };
  void open(const SaveSummary& s, SaveSink* sink, bool has_save);
  void enter(ui::Ui& ui) override;
  ui::Result update(ui::Ui& ui) override;
  bool saved() const { return saved_; }
  const MessageOverlay& message() const { return msg_; }

 private:
  SaveSummary sum_;
  SaveSink* sink_ = nullptr;
  bool has_save_ = false, saved_ = false, close_after_msg_ = false;
  MessageOverlay msg_;
};

// framed = false: the caller already drew the card (pixel styles skip the inner panel).
void draw_save_card(ui::Painter& p, const SaveSummary& s, ui::Rect r, bool framed = true);

}  // namespace pif::screens
