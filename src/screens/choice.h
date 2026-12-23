#pragma once
#include <cstdint>

#include "ui/ui.h"

// Event prompts on the bottom screen (docs/TOUCH_UI.md 5.2): while a message
// is shown on the top screen, the bottom screen is one "tap to continue"
// target; when the event asks a question, its choices become buttons here.
// Buttons work as upstream: D-pad moves the cursor (wrapping), A picks, B
// picks the cancel value when the event allows cancelling.
namespace pif::screens {

struct Prompt {
  enum class Mode : uint8_t { None, Reading, Continue, Choices };
  Mode mode = Mode::None;
  uint32_t serial = 0;  // changes with every new message or choice set
  int count = 0;
  static constexpr int kMaxChoices = 12;
  const char* choices[kMaxChoices] = {};
  int cancel_value = -1;  // value B returns (-1: B does nothing)
};

struct PromptResult {
  enum class Kind : uint8_t { None, Advance, Choose };
  Kind kind = Kind::None;
  int value = -1;  // Choose: the choice index, or the cancel value
};

class ChoicePanel {
 public:
  enum : ui::Id { kContinueId = 40, kChoice0 = 41 };

  PromptResult update(ui::Ui& ui, const Prompt& p);
  int cursor() const { return cursor_; }
  // Where choice i of n sits (public for tests and the doc's layout table).
  static ui::Rect choice_rect(int i, int n);

 private:
  uint32_t serial_ = 0xFFFFFFFF;
  int cursor_ = 0;
};

}  // namespace pif::screens
