#pragma once
#include <cstdint>

#include "ui/touch.h"

// One frame of input for the UI: raw keys, the semantic action they mean,
// and the touch gesture state (docs/TOUCH_UI.md section 7.1).
namespace pif::ui {

// Same bit values as libctru's KEY_* (checked by a static_assert in the 3DS
// build), so host tests need no libctru.
namespace keys {
constexpr uint32_t A = 1u << 0, B = 1u << 1, Select = 1u << 2, Start = 1u << 3;
constexpr uint32_t DRight = 1u << 4, DLeft = 1u << 5, DUp = 1u << 6, DDown = 1u << 7;
constexpr uint32_t R = 1u << 8, L = 1u << 9, X = 1u << 10, Y = 1u << 11;
constexpr uint32_t ZL = 1u << 14, ZR = 1u << 15, Touch = 1u << 20;
constexpr uint32_t CRight = 1u << 28, CLeft = 1u << 29, CUp = 1u << 30, CDown = 1u << 31;
constexpr uint32_t Up = DUp | CUp, Down = DDown | CDown, Left = DLeft | CLeft, Right = DRight | CRight;
}  // namespace keys

enum class Act : uint8_t { None, Up, Down, Left, Right, Confirm, Cancel, PrevPage, NextPage, Alt, Aux, Start };

struct InputFrame {
  uint32_t down = 0, held = 0;
  Act act = Act::None;
  Touch touch;
};

// First action in priority order: confirm/cancel before movement.
Act act_from_keys(uint32_t down);

}  // namespace pif::ui
