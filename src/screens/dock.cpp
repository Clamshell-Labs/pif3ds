#include "screens/dock.h"

#include <cstdio>

namespace pif::screens {

using ui::Act;
using ui::Align;

DockPanel::Action DockPanel::update(ui::Ui& ui, const DockInfo& info, const mon::MonData* data,
                                    ui::SpriteSource* sprites) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  Action a;
  if (th.pixel) {
    ui::draw_ground(p, {0, 24, 320, 216});
    const ui::Rect m = minimap_rect();
    ui::draw_card(p, {static_cast<int16_t>(m.x - 6), static_cast<int16_t>(m.y - 6), static_cast<int16_t>(m.w + 12),
                      static_cast<int16_t>(m.h + 12)},
                  false, ui::theme().panel, 0.2f);
  }
  ui::draw_footer(p, {0, 0, 320, 24});
  ui::ground_text(p, 6, 4, info.map_name, 0.5f, th.accent, Align::Left, 0.3f);
  char buf[32];
  std::snprintf(buf, sizeof buf, "Badges %d   %02d:%02d", info.badges, info.hour, info.minute);
  ui::ground_text(p, 314, 5, buf, 0.45f, th.text, Align::Right, 0.3f);

  ui::Style st;
  st.disabled = !info.enabled;
  const int n = info.party ? info.party->count : 0;
  for (int i = 0; i < mon::kPartySize; ++i) {
    const ui::Rect r = member_rect(i);
    if (i >= n) {
      ui::draw_panel(p, r, false, 0.3f);
      continue;
    }
    const mon::Pokemon& m = info.party->mons[i];
    if (ui.button(static_cast<ui::Id>(kMember0 + i), r, "", st)) a = Action{m.egg() ? Kind::Party : Kind::Summary, i};
    const int h = sprites ? sprites->battler(mon::art_body(m), mon::art_head(m), mon::art_pick(m), mon::art_shiny(m)) : -1;
    if (h >= 0) draw_battler_icon(p, sprites, h, r.x + 1, r.y + 1, r.w - 2, r.h - 8, 0.55f);
    else if (data) p.text(r.x + r.w / 2, r.y + 14, "?", 0.6f, th.dim, Align::Center, 0.55f);
    if (m.egg()) continue;
    const int total = m.stats[mon::kHp];
    p.rect(r.x + 3, r.y + r.h - 6, r.w - 6, 3, 0x303030FF, 0.56f);
    p.rect(r.x + 3, r.y + r.h - 6, (r.w - 6) * (total > 0 ? static_cast<float>(m.hp) / total : 0.0f), 3,
           hp_bar_colour(m.hp, total), 0.57f);
    std::snprintf(buf, sizeof buf, "%u", m.level);
    p.text(r.x + r.w - 3, r.y + 1, buf, 0.35f, th.text, Align::Right, 0.57f);
  }

  static const char* const kLabels[3] = {"Pok\xC3\xA9mon", "Bag", "Save"};
  static const Kind kKinds[3] = {Kind::Party, Kind::Bag, Kind::Save};
  ui::Style ds = st;
  if (!info.enabled) ds.disabled = true;
  for (int i = 0; i < 3; ++i) {
    ui::Style s = ds;
    s.glyph = info.focused || i ? nullptr : "X";
    static const uint32_t kColours[3] = {0x38B858FFu, 0xF0B030FFu, 0x4888D8FFu};  // as the START menu
    if (th.pixel) s.colour = kColours[i];
    if (ui.button(static_cast<ui::Id>(kPartyId + i), dock_rect(i), kLabels[i], s)) a = Action{kKinds[i], 0};
    if (n == 0 && i == 0 && a.kind == Kind::Party) a = Action{};  // nothing to show yet
  }
  if (info.focused && ui.act(Act::Cancel)) {
    ui.consume();
    a = Action{Kind::Leave, 0};
  }
  if (!info.enabled) p.rect(0, 24, 320, 216, 0x00000060, 0.8f);
  return a;
}

}  // namespace pif::screens
