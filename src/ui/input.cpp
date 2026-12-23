#include "ui/input.h"

namespace pif::ui {

Act act_from_keys(uint32_t d) {
  if (d & keys::A) return Act::Confirm;
  if (d & keys::B) return Act::Cancel;
  if (d & keys::Start) return Act::Start;
  if (d & keys::X) return Act::Alt;
  if (d & keys::Y) return Act::Aux;
  if (d & keys::L) return Act::PrevPage;
  if (d & keys::R) return Act::NextPage;
  if (d & keys::Up) return Act::Up;
  if (d & keys::Down) return Act::Down;
  if (d & keys::Left) return Act::Left;
  if (d & keys::Right) return Act::Right;
  return Act::None;
}

}  // namespace pif::ui
