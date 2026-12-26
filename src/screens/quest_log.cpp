#include "screens/quest_log.h"

#include "ui/wrap.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

namespace {
// By world::ScriptData::QuestKind; the colours are the game's, dark enough for a white card.
constexpr uint32_t kColours[] = {0xD09820FF, 0x5078A8FF, 0xE0B000FF, 0xB02828FF, 0x389848FF};
const char* const kKinds[] = {"Hotel quest", "Field quest", "Legendary quest", "Team Rocket mission", "Main quest"};
}  // namespace

void QuestLogScreen::open(const world::GameState* gs, const world::ScriptData* scripts) {
  gs_ = gs;
  scripts_ = scripts;
  frame_ = 0;
  wrapped_ = 0;
  show(false);
}

void QuestLogScreen::show(bool completed) {
  done_ = completed;
  cursor_ = scroll_ = 0;
  refresh();
}

void QuestLogScreen::refresh() {
  n_ = count_[0] = count_[1] = 0;
  world::ScriptData::QuestInfo info;
  for (int i = 0; i < gs_->quest_count; ++i) {
    if (!scripts_ || !scripts_->quest_info(gs_->quests[i].id, &info)) continue;
    ++count_[gs_->quests[i].done];
    if (gs_->quests[i].done == done_) index_[n_++] = i;
  }
}

bool QuestLogScreen::quest(int row, world::ScriptData::QuestInfo* out) const {
  return row >= 0 && row < n_ && scripts_->quest_info(gs_->quests[index_[row]].id, out);
}

void QuestLogScreen::enter(ui::Ui& ui) { ui.focus(static_cast<ui::Id>(n_ ? kRow0 : kTabsId)); }

void QuestLogScreen::set_cursor(int c, ui::Ui& ui) {
  if (n_ == 0) return;
  cursor_ = c < 0 ? 0 : c >= n_ ? n_ - 1 : c;
  if (cursor_ < scroll_) scroll_ = cursor_;
  if (cursor_ >= scroll_ + kRows) scroll_ = cursor_ - kRows + 1;
  ui.focus(static_cast<ui::Id>(kRow0 + (cursor_ - scroll_)));
}

ui::Result QuestLogScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  if (!gs_) return ui::Result::Pop;
  ++frame_;
  ui::draw_ground(p, {0, 0, 320, 240});
  char side[32], completed[32];
  std::snprintf(side, sizeof side, "Side Quests: %d", count_[0]);
  std::snprintf(completed, sizeof completed, "Completed: %d", count_[1]);
  const char* const labels[2] = {side, completed};
  bool want = ui.tabs(kTabsId, rect_of(0, 0, 320, 30), labels, 2, done_) != 0;
  if (ui.act(Act::PrevPage) || ui.act(Act::NextPage)) {
    ui.consume();
    want = !done_;
  }
  switch (ui.swipe(rect_of(0, 32, 320, 168))) {
    case ui::Swipe::Left: want = true; break;
    case ui::Swipe::Right: want = false; break;
    case ui::Swipe::Up: set_cursor(cursor_ + kRows, ui); break;
    case ui::Swipe::Down: set_cursor(cursor_ - kRows, ui); break;
    default: break;
  }
  if (want != done_) {
    const bool in_tabs = ui.focused() == kTabsId;
    show(want);
    if (!in_tabs) enter(ui);
  }

  const ui::Id f = ui.focused();
  if (f >= kRow0 && f < kRow0 + kRows && n_ > 0) {
    if (ui.act(Act::Up)) {
      ui.consume();
      if (cursor_ == 0) ui.focus(kTabsId);
      else set_cursor(cursor_ - 1, ui);
    } else if (ui.act(Act::Down) && cursor_ + 1 < n_) {  // Down on the last one goes on to Back
      ui.consume();
      set_cursor(cursor_ + 1, ui);
    }
  }
  if (n_ == 0) ui::ground_text(p, 160, 100, done_ ? "No completed quests" : "No side quests", 0.5f, th.dim, Align::Center);
  if (th.pixel && n_ > 0) ui::draw_card(p, {4, 34, 312, 168}, false, ui::theme().panel, 0.4f);
  for (int k = 0; k < kRows && scroll_ + k < n_; ++k) {
    const int c = scroll_ + k;
    const ui::Rect r = row_rect(k);
    const ui::Id id = static_cast<ui::Id>(kRow0 + k);
    const bool was = c == cursor_;
    world::ScriptData::QuestInfo info;
    if (!quest(c, &info)) continue;
    const uint32_t colour = kColours[info.kind < 5 ? info.kind : 0];
    if (th.pixel) {
      pixel_list_row(ui, id, r, was, info.name, nullptr, k + 1 < kRows && c + 1 < n_ && c + 1 != cursor_);
    } else {
      ui.button(id, r, "");
      p.text(r.x + 12, r.y + 7, info.name, 0.5f, th.text, Align::Left, 0.55f);
      if (was) p.outline(r.x, r.y, r.w, r.h, 1, th.accent, 0.56f);
    }
    if (!was || !th.pixel) p.rect(r.x + 3, r.y + 5, 4, r.h - 10, colour, 0.56f);
    if (ui.focused() == id) cursor_ = c;
  }
  if (th.pixel) {
    pixel_scrollbar(p, 302, 40, 156, scroll_, kRows, n_);
  } else if (n_ > kRows) {
    p.rect(300, 36, 10, 164, th.panel, 0.5f);
    p.rect(300, 36 + 164.0f * scroll_ / n_, 10, 164.0f * kRows / n_, th.dim, 0.51f);
  }

  ui::draw_footer(p, {0, 204, 320, 36});
  ui::Style back;
  back.glyph = "B";
  if (ui.button(kBackId, rect_of(8, 208, 96, 28), "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    return ui::Result::Pop;
  }
  return ui::Result::Stay;
}

void QuestLogScreen::draw_top(ui::Painter& p) {
  const ui::Theme& th = ui::theme();
  ui::draw_top_sheet(p, 0x101420E0);
  if (th.pixel) {
    ui::draw_top_title(p, "Quest Log");
    ui::draw_card(p, {8, 30, 384, 200}, false, ui::theme().panel, 0.75f);
  } else {
    p.text(12, 8, "Quest Log", 0.5f, th.accent, Align::Left, 0.8f);
  }
  world::ScriptData::QuestInfo q;
  if (!quest(cursor_, &q)) {
    p.text(200, 116, done_ ? "No completed quests" : "No side quests", 0.55f, th.dim, Align::Center, 0.8f);
    return;
  }
  const uint32_t colour = kColours[q.kind < 5 ? q.kind : 0];
  p.text(20, 40, q.name, 0.6f, th.text, Align::Left, 0.8f);
  p.rect(20, 66, 4, 12, colour, 0.8f);
  p.text(30, 63, kKinds[q.kind < 5 ? q.kind : 0], 0.45f, th.dim, Align::Left, 0.8f);
  if (q.place[0]) p.text(20, 82, q.place, 0.5f, th.accent, Align::Left, 0.8f);
  // Whoever gave it, walking on the spot.
  if (q.picture) p.still_part(q.picture, static_cast<float>(372 - q.frame_w), 98.0f - q.frame_h, frame_ / 12 % 4 * q.frame_w, 0, q.frame_w, q.frame_h, 0.8f);
  const uint32_t id = gs_->quests[index_[cursor_]].id;
  if (id != wrapped_) {
    wrapped_ = id;
    wrap_n_ = ui::wrap_text(p, q.description, 0.5f, 356, &wrap_[0][0], kWrapChars, kWrapLines);
  }
  p.rect(20, 102, 360, 1, th.edge, 0.8f);
  for (int i = 0; i < wrap_n_; ++i) p.text(20, 108 + 16.0f * i, wrap_[i], 0.5f, th.text, Align::Left, 0.8f);
  p.text(q.picture ? 364.0f - q.frame_w : 380.0f, 63, done_ ? "Completed" : "Not completed", 0.45f, done_ ? th.ok : th.dim, Align::Right, 0.8f);
}

}  // namespace pif::screens
