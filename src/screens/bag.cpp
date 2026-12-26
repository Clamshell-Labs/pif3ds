#include "screens/bag.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "core/symbol.h"
#include "mon/item_effects.h"
#include "mon/medicine.h"
#include "screens/storage.h"
#include "ui/wrap.h"
#include "world/mart.h"
#include "world/world.h"

namespace pif::screens {

using ui::Act;
using ui::Align;

namespace {
// Settings.bag_pocket_names, shortened to fit eight 40 px tabs.
const char* const kPocketTabs[BagScreen::kPockets] = {"Items", "Med", "Balls", "TMs", "Berry", "Mail", "Battle", "Key"};
const char* const kPocketNames[BagScreen::kPockets] = {"Items", "Medicine", "Pok\xC3\xA9 Balls", "TMs & HMs",
                                                       "Berries", "Mail", "Battle Items", "Key Items"};

constexpr int kMachines = 4, kKeyItems = 8;  // pockets
constexpr uint32_t kDnaReverser = symbol_hash("DNAREVERSER"), kInfiniteReversers = symbol_hash("INFINITEREVERSERS");
bool is_reverser(uint32_t item) { return item == kDnaReverser || item == kInfiniteReversers; }

// BOXLINK: the Elite Four, Mt. Silver, the dream sequence and Victory Road.
bool no_coverage(int map) {
  static const int kMaps[] = {315, 316, 317, 318, 328, 343, 722, 723, 724, 720, 304, 306, 307};
  for (int m : kMaps)
    if (m == map) return true;
  return map >= 776 && map <= 784;
}
// The PC's icon_register: a small SELECT button beside a registered item.
void draw_registered(ui::Painter& p, int x, int y, bool on_green) {
  p.rect(x, y, 30, 13, on_green ? 0xF8F8F8FFu : 0x687880FFu, 0.56f);
  p.text(x + 15.0f, y + 1.0f, "SEL", 0.35f, on_green ? 0x207038FFu : 0xFFFFFFFFu, Align::Center, 0.57f);
}
}  // namespace

void BagScreen::open(world::GameState* gs, const world::ScriptData* items, const mon::MonData* data, PartyScreen* party,
                     ui::SpriteSource* sprites, FusionScreen* fusion, EvolutionScreen* evo, DexSink* dex) {
  gs_ = gs;
  fusion_ = fusion;
  evo_ = evo;
  dex_ = dex;
  asking_ = after_msg_ = Ask::None;
  gs_->field_item = 0;
  teleporting_ = false;
  next_ = nullptr;
  items_ = items;
  data_ = data;
  party_ = party;
  sprites_ = sprites;
  using_ = 0;
  choosing_ = tossing_ = false;
  quick_ = Quick::No;
  chosen_ = 0;
  msg_.clear();
  cursor_ = scroll_ = 0;
  refresh();
  // Open on the first pocket that has something, as upstream remembers the last one.
  if (n_ == 0)
    for (int pk = 1; pk <= kPockets && n_ == 0; ++pk) {
      pocket_ = pk;
      refresh();
    }
  if (n_ == 0) pocket_ = 1, refresh();
}

void BagScreen::choose_to_give() {
  choosing_ = true;
  // On the first thing that can be held.
  for (int pk = 1; pk <= kPockets; ++pk) {
    pocket_ = pk;
    cursor_ = scroll_ = 0;
    refresh();
    for (int i = 0; i < n_; ++i) {
      if (!can_give(gs_->bag_item(index_[i]))) continue;
      cursor_ = i;
      refresh();
      return;
    }
  }
}

void BagScreen::use_item(uint32_t item) {
  const int pk = items_ ? items_->item_pocket(item) : 1;
  pocket_ = pk ? pk : 1;
  cursor_ = scroll_ = 0;
  refresh();
  for (int i = 0; i < n_; ++i)
    if (gs_->bag_item(index_[i]) == item) cursor_ = i;
  refresh();
  quick_ = Quick::Start;
}

// The items with an ItemHandlers::UseInField in the Kanto game that do something here.
bool BagScreen::can_register(uint32_t item) {
  static constexpr uint32_t kItems[] = {
      symbol_hash("TOWNMAP"), symbol_hash("LANTERN"), symbol_hash("TELEPORTER"), symbol_hash("SLEEPINGBAG"),
      symbol_hash("ROCKETUNIFORM"), symbol_hash("FAVORITEOUTFIT"), symbol_hash("EMERGENCYWHISTLE"),
      symbol_hash("DREAMMIRROR"), symbol_hash("STRANGEPLANT"), symbol_hash("REVEALGLASS"), symbol_hash("BOXLINK"),
      symbol_hash("FUSIONREPEL"), symbol_hash("REPEL"), symbol_hash("SUPERREPEL"), symbol_hash("MAXREPEL"),
      symbol_hash("BLACKFLUTE"), symbol_hash("WHITEFLUTE"), symbol_hash("HONEY"), symbol_hash("ESCAPEROPE"),
      symbol_hash("SACREDASH"), symbol_hash("BICYCLE"), symbol_hash("RACEBIKE"), symbol_hash("OLDROD"),
      symbol_hash("GOODROD"), symbol_hash("SUPERROD"), symbol_hash("COINCASE"), symbol_hash("EXPALL"),
      symbol_hash("EXPALLOFF"), symbol_hash("POKERADAR")};
  for (uint32_t k : kItems)
    if (k == item) return true;
  return FusionScreen::is_splicers(item) || QuestLogScreen::is_journal(item);
}

void BagScreen::refresh() {
  n_ = 0;
  for (int i = 0; i < gs_->bag_count() && n_ < kMaxShown; ++i) {
    const int pk = items_ ? items_->item_pocket(gs_->bag_item(i)) : 1;
    if ((pk ? pk : 1) == pocket_) index_[n_++] = i;
  }
  if (cursor_ >= n_) cursor_ = n_ > 0 ? n_ - 1 : 0;
  if (scroll_ > cursor_) scroll_ = cursor_;
  if (cursor_ >= scroll_ + kRows) scroll_ = cursor_ - kRows + 1;
  bag_rev_ = gs_->revision();
}

void BagScreen::set_cursor(int c, ui::Ui& ui) {
  if (n_ == 0) return;
  cursor_ = (c % n_ + n_) % n_;  // wraps like upstream's list
  if (cursor_ < scroll_) scroll_ = cursor_;
  if (cursor_ >= scroll_ + kRows) scroll_ = cursor_ - kRows + 1;
  ui.focus(static_cast<ui::Id>(kRow0 + (cursor_ - scroll_)));
}

void BagScreen::enter(ui::Ui& ui) { ui.focus(static_cast<ui::Id>(n_ ? kRow0 : kTabsId)); }

// can_hold?: anything but Key Items and machines.
bool BagScreen::can_give(uint32_t item) const {
  world::ScriptData::ItemInfo info;
  return item && data_ && items_ && items_->item_info(item, &info) && info.type != 6 && info.pocket != 8 &&
         data_->machine_move(item) == mon::kNone16 && data_->item_number(item) != 0;
}

BagScreen::Go BagScreen::give_selected() {
  const uint32_t item = selected_item();
  if (!can_give(item)) return Go::Stay;
  if (!party_ || gs_->party.count == 0) {
    msg_.show("There is no Pok\xC3\xA9mon.");
    return Go::Stay;
  }
  next_ = nullptr;
  using_ = item;
  giving_ = true;
  teach_move_ = mon::kNone16;
  party_->open(data_, &gs_->party, sprites_, nullptr, "", 0, PartyScreen::Mode::Choose, "Give to which Pok\xC3\xA9mon?");
  return Go::Push;
}

BagScreen::Go BagScreen::use_selected() {
  const uint32_t item = selected_item();
  if (!item) return Go::Stay;
  next_ = nullptr;
  giving_ = false;
  if (choosing_) {
    if (!can_give(item)) {
      const char* name = items_ ? items_->item_name(item) : nullptr;
      char text[96];
      std::snprintf(text, sizeof text, "The %s can't be held.", name ? name : "item");
      msg_.show(text);
      return Go::Stay;
    }
    chosen_ = item;
    return Go::Close;
  }
  if (item == symbol_hash("BOXLINK") && pc_) {
    if (no_coverage(gs_->map_id) || gs_->on_trip()) {
      msg_.show("There doesn't seem to be any network coverage here...");
      return Go::Stay;
    }
    pc_->open(gs_, data_, sprites_);
    next_ = pc_;
    return Go::Push;
  }
  if (QuestLogScreen::is_journal(item) && quests_) {
    quests_->open(gs_, items_);
    next_ = quests_;
    return Go::Push;
  }
  if (use_at_once(item)) return Go::Stay;
  if (FusionScreen::is_splicers(item) && fusion_) {
    if (gs_->party.count == 0) {
      msg_.show("There is no Pok\xC3\xA9mon.");
      return Go::Stay;
    }
    if (!fusion_->open(data_, gs_, item, sprites_)) return Go::Stay;
    next_ = fusion_;
    return Go::Push;
  }
  const bool teleporter = item == symbol_hash("TELEPORTER");
  if ((teleporter || item == symbol_hash("TOWNMAP")) && town_map_ && town_map_->ready()) {
    if (const char* why = teleporter ? world::fly_problem(*gs_) : nullptr) {
      msg_.show(why);
      return Go::Stay;
    }
    if (teleporter) town_map_->open(TownMapScreen::Mode::Fly, "Teleport to where?");
    else town_map_->open(TownMapScreen::Mode::View, "Town Map");
    teleporting_ = teleporter;
    next_ = town_map_;
    return Go::Push;
  }
  if (item == symbol_hash("ROCKETUNIFORM") && gs_->switch_on(1037)) {  // useRocketUniform
    const bool on = !gs_->in_rocket_outfit();
    gs_->wear_rocket_outfit(on);
    msg_.show(on ? "You put on the Team Rocket uniform." : "You took off the Team Rocket uniform.");
    return Go::Stay;
  }
  if (item == symbol_hash("SILPHSCOPE")) {
    // Pokémon Tower asks for it on the player's head (IF's Outfit menu).
    const bool on = gs_->hat != symbol_hash("silphscope");
    gs_->hat = on ? symbol_hash("silphscope") : 0;
    gs_->touch();
    msg_.show(on ? "You put on the Silph Scope." : "You took off the Silph Scope.");
    return Go::Stay;
  }
  if (item == symbol_hash("LANTERN")) {  // useLantern
    const bool dark = gs_->dark_map && !gs_->flash_used;
    if (dark) gs_->flash_used = true;
    msg_.show(dark ? "The Lantern illuminated the area!" : "It's already illuminated...");
    return Go::Stay;
  }
  const char* name = items_ ? items_->item_name(item) : nullptr;
  char text[160];
  if (world::World::use_repel_or_flute(*gs_, item, name ? name : "???", text, sizeof text)) {
    msg_.show(text);
    return Go::Stay;
  }
  if (world::World::is_field_item(item)) {
    gs_->field_item = item;
    return Go::Close;
  }
  world::ScriptData::ItemInfo info;
  const bool stone = items_ && items_->item_info(item, &info) && info.type == 7;
  teach_move_ = data_ ? data_->machine_move(item) : mon::kNone16;
  if (teach_move_ == mon::kNone16 && !mon::is_medicine(item) && !stone && item != symbol_hash("RARECANDY") &&
      !mon::is_special_item(item) && !mon::is_capsule(item) && !mon::forces_evolution(item) && !is_reverser(item)) {
    msg_.show("Can't use that here.");
    return Go::Stay;
  }
  if (!party_ || gs_->party.count == 0) {
    msg_.show("There is no Pok\xC3\xA9mon.");
    return Go::Stay;
  }
  using_ = item;
  static char prompt[64];
  mon::MoveInfo mi;
  if (teach_move_ != mon::kNone16 && data_->move(teach_move_, &mi))
    std::snprintf(prompt, sizeof prompt, "Teach %s to which Pok\xC3\xA9mon?", mi.name);
  else
    std::snprintf(prompt, sizeof prompt, "Use on which Pok\xC3\xA9mon?");
  party_->open(data_, &gs_->party, sprites_, nullptr, "", 0, PartyScreen::Mode::Choose, prompt);
  party_->set_teaching(teach_move_);
  return Go::Push;
}

// UseInField and UseFromBag handlers that need neither a Pokémon nor the map.
bool BagScreen::use_at_once(uint32_t item) {
  char text[96];
  if (item == symbol_hash("COINCASE")) {
    std::snprintf(text, sizeof text, "Coins: %d", static_cast<int>(gs_->coins));
    msg_.show(text);
  } else if (item == symbol_hash("EXPALL")) {
    gs_->change_item(item, symbol_hash("EXPALLOFF"));
    gs_->set_switch(920, false);
    msg_.show("The Exp All was turned off.");
  } else if (item == symbol_hash("EXPALLOFF")) {
    gs_->change_item(item, symbol_hash("EXPALL"));
    gs_->set_switch(920, true);
    msg_.show("The Exp All was turned on.");
  } else if (item == symbol_hash("SACREDASH")) {
    use_sacred_ash();
  } else if (item == symbol_hash("STRANGEPLANT")) {  // useStrangePlant
    const bool dark = gs_->dark_map && !gs_->flash_used;
    msg_.show(dark ? "The strange plant appears to be glowing." : "It had no effect");
    if (dark) gs_->flash_used = true;
  } else {
    return false;
  }
  return true;
}

void BagScreen::use_sacred_ash() {
  if (gs_->challenge.no_reviving) {
    msg_.show("Your challenge options prevent you from reviving fainted Pok\xC3\xA9mon!");
    return;
  }
  char text[96] = "It won't have any effect.";
  int n = 0;
  for (int i = 0; i < gs_->party.count; ++i) {
    mon::Pokemon& m = gs_->party.mons[i];
    if (m.egg() || m.hp > 0) continue;
    mon::Species sp;
    mon::compose(*data_, m.body, m.head, &sp);
    m.hp = m.stats[mon::kHp];
    m.status = mon::Status::None;
    m.status_count = 0;
    for (int k = 0; k < mon::kMaxMoves; ++k)
      if (m.moves[k] != mon::kNone16) m.pp[k] = static_cast<uint8_t>(mon::total_pp(*data_, m, k));
    std::snprintf(text, sizeof text, "%s's HP was restored.", mon::display_name(m, sp));
    ++n;
  }
  if (n > 1) std::snprintf(text, sizeof text, "The HP of %d Pok\xC3\xA9mon was restored.", n);
  if (n) gs_->add_item(symbol_hash("SACREDASH"), -1);
  msg_.show(text);
}

bool BagScreen::use_special(uint32_t item, mon::Pokemon& m, const char* name) {
  char text[160] = "It won't have any effect.";
  if (mon::is_special_item(item)) {
    if (mon::use_special_item(item, *data_, &m, name, text, sizeof text) == mon::UseResult::Used) gs_->add_item(item, -1);
    gs_->touch();
  } else if (is_reverser(item)) {
    if (m.fused()) {
      std::snprintf(question_, sizeof question_, "Should %s be reversed?", name);
      start_ask(Ask::Reverse);
      return false;
    }
  } else if (mon::is_capsule(item)) {
    ability_n_ = mon::capsule_abilities(item, *data_, m, abilities_);
    if (ability_n_) {
      if (ability_n_ == 1)
        std::snprintf(question_, sizeof question_, "Would you like to change %s's Ability to %s?", name,
                      data_->ability_name(mon::ability_at(*data_, m, abilities_[0])));
      else
        std::snprintf(question_, sizeof question_, "Change %s's Ability to which?", name);
      start_ask(Ask::Ability);
      return false;
    }
  } else if (mon::forces_evolution(item)) {
    mon::EvolutionCheck c;
    c.target = mon::forced_evolution(item, *data_, m, gs_->mon_rng);
    if (evo_ && c.target && evo_->open(data_, &m, c, sprites_, dex_, false)) {
      gs_->add_item(item, -1);
      next_ = evo_;
      return true;
    }
  }
  msg_.show(text);
  return false;
}

bool BagScreen::reverse_fusion() {
  if (!evo_ || !evo_->open_reverse(data_, &gs_->party.mons[teach_slot_], sprites_, dex_)) return false;
  if (asked_item_ == kDnaReverser) gs_->add_item(asked_item_, -1);
  next_ = evo_;
  return true;
}

void BagScreen::change_ability(int choice) {
  mon::Pokemon& m = gs_->party.mons[teach_slot_];
  mon::Species sp;
  mon::compose(*data_, m.body, m.head, &sp);
  mon::set_ability(*data_, &m, abilities_[choice]);
  gs_->add_item(asked_item_, -1);
  char text[128];
  std::snprintf(text, sizeof text, "%s's Ability changed to %s!", mon::display_name(m, sp), data_->ability_name(m.ability));
  msg_.show(text);
}

int BagScreen::sort_orders(Order* out) const {
  int n = 0;
  out[n++] = Order::Name;
  if (pocket_ == kMachines) out[n++] = Order::Number, out[n++] = Order::Type;
  else if (pocket_ != kKeyItems) out[n++] = Order::Quantity;
  return n;
}

void BagScreen::sort_pocket(Order by) {
  descending_ = by == sorted_by_ && pocket_ == sorted_pocket_ && !descending_;
  sorted_by_ = by;
  sorted_pocket_ = pocket_;
  struct Key {
    int slot = 0, first = 0, second = 0;
    char text[48] = {};
  };
  static Key keys[kMaxShown];
  for (int i = 0; i < n_; ++i) {
    Key& k = keys[i];
    k = Key{};
    k.slot = index_[i];
    const uint32_t item = gs_->bag_item(index_[i]);
    const char* name = items_ ? items_->item_name(item) : nullptr;
    if (!name) name = "";
    const uint16_t move = data_ ? data_->machine_move(item) : mon::kNone16;
    mon::MoveInfo mi;
    const bool machine = move != mon::kNone16 && data_->move(move, &mi);
    const int turn = descending_ ? -1 : 1;
    switch (by) {
      case Order::Quantity: k.first = turn * gs_->bag_quantity(index_[i]); break;
      case Order::Number:  // HMs first, either way round
        k.first = !std::strncmp(name, "HM", 2) ? 1 : !std::strncmp(name, "TM", 2) ? 2 : 3;
        k.second = k.first < 3 ? turn * std::atoi(name + 2) : 0;
        break;
      case Order::Type:
        std::snprintf(k.text, sizeof k.text, "%s", machine ? data_->type_name(mi.type) : "");
        k.first = !machine;
        k.second = machine ? mi.power : 0;
        break;
      default: std::snprintf(k.text, sizeof k.text, "%s", machine ? mi.name : name); break;
    }
  }
  const bool down = descending_;
  std::stable_sort(keys, keys + n_, [down](const Key& a, const Key& b) {
    if (a.first != b.first) return a.first < b.first;
    if (const int c = std::strcmp(a.text, b.text)) return down ? c > 0 : c < 0;
    return a.second < b.second;
  });
  int order[kMaxShown];
  for (int i = 0; i < n_; ++i) order[i] = keys[i].slot;
  gs_->reorder_bag(index_, order, n_);
  cursor_ = scroll_ = 0;
  refresh();
}

bool BagScreen::can_toss(uint32_t item) const { return item && items_ && !world::item_important(*items_, item); }

void BagScreen::start_toss() {
  asked_item_ = selected_item();
  toss_n_ = 1;
  tossing_ = gs_->item_quantity(asked_item_) > 1;
  if (!tossing_) ask_toss();
}

void BagScreen::ask_toss() {
  tossing_ = false;
  const char* name = items_->item_name(asked_item_, toss_n_ > 1);
  std::snprintf(question_, sizeof question_, "%d %s?", toss_n_, name ? name : "???");
  start_ask(Ask::Toss);
}

void BagScreen::toss() {
  const char* name = items_->item_name(asked_item_, toss_n_ > 1);
  char text[128];
  if (!gs_->add_item(asked_item_, -toss_n_)) return;
  std::snprintf(text, sizeof text, "Threw away %d %s.", toss_n_, name ? name : "???");
  msg_.show(text);
}

// "Toss out how many?" (pbChooseNumber): Up and Down change it by one, Left and Right by ten.
void BagScreen::update_quantity(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  const int max = gs_->item_quantity(asked_item_);
  if (th.pixel) ui::draw_card(p, {8, 40, 304, 124}, false, 0xF8F8F8FFu, 0.2f);
  p.text(160, 54, "Toss out how many?", 0.5f, th.text, Align::Center, 0.5f);
  const int d = ui.act(Act::Up) ? 1 : ui.act(Act::Down) ? -1 : ui.act(Act::Right) ? 10 : ui.act(Act::Left) ? -10 : 0;
  if (d) {
    ui.consume();
    const int q = toss_n_ + d;
    if (d == 1 || d == -1) toss_n_ = q > max ? 1 : q < 1 ? max : q;
    else toss_n_ = q > max ? max : q < 1 ? 1 : q;
  }
  ui::Style step;
  if (th.pixel) step.colour = 0x687880FFu;
  if (ui.button(kMinusId, rect_of(40, 90, 56, 40), "-", step)) toss_n_ = toss_n_ > 1 ? toss_n_ - 1 : max;
  if (ui.button(kPlusId, rect_of(224, 90, 56, 40), "+", step)) toss_n_ = toss_n_ < max ? toss_n_ + 1 : 1;
  char q[16];
  std::snprintf(q, sizeof q, "x%d", toss_n_);
  p.text(160, 100, q, 0.8f, th.text, Align::Center, 0.5f);
  ui::draw_footer(p, {0, 204, 320, 36});
  ui::Style cancel, ok;
  cancel.glyph = "B";
  ok.primary = true;
  ok.glyph = "A";
  if (ui.button(kBackId, rect_of(8, 208, 96, 28), "Cancel", cancel) || ui.act(Act::Cancel)) {
    ui.consume();
    tossing_ = false;
    ui.focus(static_cast<ui::Id>(kRow0 + (cursor_ - scroll_)));
    return;
  }
  const bool pressed = ui.button(kOkId, rect_of(216, 208, 96, 28), "Toss", ok);
  const ui::Id f = ui.focused();
  if (f != kOkId && f != kBackId && f != kMinusId && f != kPlusId) ui.focus(kOkId);
  if (pressed) {
    ui.consume();
    ask_toss();
  }
}

void BagScreen::start_ask(Ask a) {
  asking_ = a;
  ++ask_serial_;
}

void BagScreen::finish_medicine(int move) {
  mon::Pokemon& m = gs_->party.mons[teach_slot_];
  mon::Species sp;
  mon::compose(*data_, m.body, m.head, &sp);
  char text[160];
  std::snprintf(text, sizeof text, "It won't have any effect.");
  mon::UseContext ctx;
  ctx.data = data_;
  ctx.map_id = gs_->map_id;
  ctx.move = move;
  ctx.no_healing = gs_->challenge.no_heals_field;
  ctx.no_reviving = gs_->challenge.no_reviving;
  if (mon::use_medicine(asked_item_, &m, mon::display_name(m, sp), text, sizeof text, ctx) == mon::UseResult::Used)
    gs_->add_item(asked_item_, -1);
  msg_.show(text);
}

// pbGiveItemToPokemon, after "Would you like to switch the two items?" if it holds one.
void BagScreen::finish_giving() {
  mon::Pokemon& m = gs_->party.mons[teach_slot_];
  mon::Species sp;
  mon::compose(*data_, m.body, m.head, &sp);
  const char* name = mon::display_name(m, sp);
  const uint16_t item = data_->item_number(asked_item_);
  char text[160];
  gs_->add_item(asked_item_, -1);
  if (m.item) {
    if (!gs_->add_item(data_->item_hash(m.item), 1)) {
      gs_->add_item(asked_item_, 1);
      msg_.show("The Bag is full. The Pok\xC3\xA9mon's item could not be removed.");
      return;
    }
    std::snprintf(text, sizeof text, "Took the %s from %s and gave it the %s.", data_->item_name(m.item), name,
                  data_->item_name(item));
  } else {
    std::snprintf(text, sizeof text, "%s is now holding the %s.", name, data_->item_name(item));
  }
  m.item = item;
  msg_.show(text);
}

// The party screen closed with Pokémon i picked for using_.
bool BagScreen::party_picked(int i, ui::Ui&) {
  const uint32_t item = asked_item_;
  mon::Pokemon& m = gs_->party.mons[i];
  mon::Species sp;
  mon::compose(*data_, m.body, m.head, &sp);
  const char* name = mon::display_name(m, sp);
  char text[160];
  teach_slot_ = i;
  if (m.egg() && (giving_ || !mon::is_incubator(item))) {
    msg_.show(giving_ ? "Eggs can't hold items." : "It won't have any effect.");
    return false;
  }
  if (giving_) {
    if (!m.item) {
      finish_giving();
      return false;
    }
    const char* held = data_->item_name(m.item);
    const char c = held[0] | 0x20;
    const char* art = data_->item_hash(m.item) == symbol_hash("LEFTOVERS")              ? "some"
                      : c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' ? "an"
                                                                                  : "a";
    std::snprintf(text, sizeof text, "%s is already holding %s %s.", name, art, held);
    msg_.show(text);
    after_msg_ = Ask::SwitchItems;
    return false;
  }
  if (teach_move_ != mon::kNone16) {
    mon::MoveInfo mi;
    data_->move(teach_move_, &mi);
    const mon::TeachCheck c = mon::can_teach(*data_, m, teach_move_);
    if (c == mon::TeachCheck::Ok && mon::move_count(m) < mon::kMaxMoves) {
      finish_teaching(mon::move_count(m));
    } else if (c == mon::TeachCheck::Ok) {
      start_ask(Ask::Forget);
    } else {
      std::snprintf(text, sizeof text, c == mon::TeachCheck::Knows ? "%s already knows %s." : "%s can't learn %s.", name,
                    mi.name);
      msg_.show(text);
    }
    return false;
  }
  if (mon::is_special_item(item) || mon::is_capsule(item) || mon::forces_evolution(item) || is_reverser(item))
    return use_special(item, m, name);
  if (mon::is_medicine(item)) {
    if (mon::medicine_move_prompt(item)) start_ask(Ask::MedicineMove);
    else finish_medicine(-1);
    return false;
  }
  if (item == symbol_hash("RARECANDY")) {
    if (m.hp == 0 && gs_->challenge.no_reviving) {  // the higher max. HP would bring it back
      msg_.show("Your challenge options prevent you from reviving fainted Pok\xC3\xA9mon!");
      return false;
    }
    const int cap = gs_->challenge.level_caps ? data_->level_cap(gs_->badge_count(), gs_->difficulty() == world::GameState::kHard) : 0;
    if (evo_ && (cap == 0 || m.level < cap) && m.level < data_->max_level() && evo_->open_rare_candy(data_, &m, gs_->map_id, gs_->day(), sprites_, dex_)) {
      gs_->set_variable(265, gs_->variable(265) + 1);  // VAR_STAT_RARE_CANDY
      gs_->add_item(item, -1);
      next_ = evo_;
      return true;
    }
  } else {
    const mon::EvolutionCheck c = mon::check_evolution_on_item(*data_, m, item, gs_->day());
    if (evo_ && c.target && evo_->open(data_, &m, c, sprites_, dex_, false)) {
      gs_->add_item(item, -1);
      next_ = evo_;
      return true;
    }
  }
  msg_.show("It won't have any effect.");
  return false;
}

// "TM86 Grass Knot": a machine's name with its move, as in the game's Bag. The text lasts until the next call.
const char* BagScreen::item_label(uint32_t item) const {
  const char* name = items_ ? items_->item_name(item) : nullptr;
  const uint16_t move = data_ ? data_->machine_move(item) : mon::kNone16;
  mon::MoveInfo mi;
  if (!name || move == mon::kNone16 || !data_->move(move, &mi)) return name;
  static char text[64];
  std::snprintf(text, sizeof text, "%s %s", name, mi.name);
  return text;
}

// pbLearnMove with a machine; slot is the move to replace or the free one.
void BagScreen::finish_teaching(int slot) {
  mon::Pokemon& m = gs_->party.mons[teach_slot_];
  mon::Species sp;
  mon::MoveInfo mi, old;
  mon::compose(*data_, m.body, m.head, &sp);
  if (!data_->move(teach_move_, &mi)) return;
  char text[128];
  const char* name = mon::display_name(m, sp);
  if (slot >= mon::kMaxMoves) {
    std::snprintf(text, sizeof text, "%s did not learn %s.", name, mi.name);
  } else {
    if (slot < mon::move_count(m) && data_->move(m.moves[slot], &old))
      std::snprintf(text, sizeof text, "%s forgot %s and learned %s!", name, old.name, mi.name);
    else
      std::snprintf(text, sizeof text, "%s learned %s!", name, mi.name);
    mon::teach_move(*data_, &m, teach_move_, slot);
    gs_->touch();
  }
  msg_.show(text);
}

ui::Result BagScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  if (!gs_) return ui::Result::Pop;
  if (teleporting_) {  // back from the town map
    teleporting_ = false;
    if (world::TownMap::Place to; town_map_->chosen(&to)) {
      gs_->field_move = {symbol_hash("TELEPORTER"), -1, to.map, to.fly_x, to.fly_y};
      return ui::Result::Pop;
    }
  }
  // Back from the party pick: use the item on the chosen Pokémon.
  next_ = nullptr;
  if (using_) {
    asked_item_ = using_;
    using_ = 0;
    const int i = party_ ? party_->chosen() : -1;
    if (i >= 0 && i < gs_->party.count && party_picked(i, ui)) return ui::Result::Push;
  }
  if (quick_ == Quick::Start) {
    quick_ = Quick::Running;
    const Go go = use_selected();
    if (go != Go::Stay) return go == Go::Push ? ui::Result::Push : ui::Result::Pop;
  }
  if (gs_->revision() != bag_rev_) refresh();
  ui::draw_ground(p, {0, 0, 320, 240});
  if (msg_.active()) {
    if (msg_.update(ui) && after_msg_ != Ask::None) {
      start_ask(after_msg_);
      after_msg_ = Ask::None;
    }
    return ui::Result::Stay;
  }
  if (tossing_) {
    update_quantity(ui);
    return ui::Result::Stay;
  }
  if (asking_ != Ask::None) {
    Order orders[4];
    Prompt ask;
    ask.mode = Prompt::Mode::Choices;
    ask.serial = ask_serial_;
    mon::MoveInfo mi[mon::kMaxMoves];
    if (asking_ == Ask::Ability && ability_n_ > 1) {
      for (int i = 0; i < ability_n_; ++i)
        ask.choices[i] = data_->ability_name(mon::ability_at(*data_, gs_->party.mons[teach_slot_], abilities_[i]));
      ask.choices[ability_n_] = "Cancel";
      ask.count = ability_n_ + 1;
      ask.cancel_value = ability_n_;
    } else if (asking_ == Ask::Sort) {
      static const char* const kOrders[] = {"", "Alphabetically", "By quantity", "By number", "By move type"};
      const int n = sort_orders(orders);
      for (int i = 0; i < n; ++i) ask.choices[i] = kOrders[static_cast<int>(orders[i])];
      ask.choices[n] = "Cancel";
      ask.count = n + 1;
      ask.cancel_value = n;
    } else if (asking_ == Ask::SwitchItems || asking_ == Ask::Reverse || asking_ == Ask::Ability || asking_ == Ask::Toss) {
      ask.choices[0] = "Yes";
      ask.choices[1] = "No";
      ask.count = 2;
      ask.cancel_value = 1;
    } else {
      int n = 0;
      for (uint16_t move : gs_->party.mons[teach_slot_].moves)
        if (data_->move(move, &mi[n])) ask.choices[n] = mi[n].name, ++n;
      ask.choices[n] = asking_ == Ask::Forget ? "Don't teach it" : "Cancel";
      ask.count = n + 1;
      ask.cancel_value = n;
    }
    const PromptResult r = choices_.update(ui, ask);
    if (r.kind == PromptResult::Kind::Choose) {
      const Ask was = asking_;
      asking_ = Ask::None;
      ui.consume();
      if (was == Ask::Forget) finish_teaching(r.value);
      else if (was == Ask::SwitchItems && r.value == 0) finish_giving();
      else if (was == Ask::Sort && r.value < ask.cancel_value) sort_pocket(orders[r.value]);
      else if (was == Ask::Toss && r.value == 0) toss();
      else if (was == Ask::Ability && r.value < ability_n_) change_ability(r.value);
      else if (was == Ask::Reverse && r.value == 0 && reverse_fusion()) return ui::Result::Push;
      else if (was == Ask::MedicineMove && r.value + 1 < ask.count) finish_medicine(r.value);
      ui.focus(static_cast<ui::Id>(kRow0 + (cursor_ - scroll_)));
    }
    return ui::Result::Stay;
  }

  if (quick_ == Quick::Running) return ui::Result::Pop;
  const int tab = ui.tabs(kTabsId, rect_of(0, 0, 320, 30), kPocketTabs, kPockets, pocket_ - 1) + 1;
  if (tab != pocket_) {
    pocket_ = tab;
    cursor_ = scroll_ = 0;
    refresh();
  }
  if (ui.act(Act::PrevPage) || ui.act(Act::NextPage)) {
    pocket_ = (pocket_ - 1 + (ui.act(Act::PrevPage) ? kPockets - 1 : 1)) % kPockets + 1;
    ui.consume();
    cursor_ = scroll_ = 0;
    refresh();
  }
  const ui::Rect list = rect_of(0, 32, 320, 168);
  switch (ui.swipe(list)) {
    case ui::Swipe::Left: pocket_ = pocket_ % kPockets + 1; cursor_ = scroll_ = 0; refresh(); break;
    case ui::Swipe::Right: pocket_ = (pocket_ + kPockets - 2) % kPockets + 1; cursor_ = scroll_ = 0; refresh(); break;
    case ui::Swipe::Up: set_cursor(cursor_ + kRows < n_ ? cursor_ + kRows : n_ - 1, ui); break;
    case ui::Swipe::Down: set_cursor(cursor_ - kRows > 0 ? cursor_ - kRows : 0, ui); break;
    default: break;
  }

  Go go = Go::Stay;
  if (n_ == 0) ui::ground_text(p, 160, 100, "Nothing here.", 0.5f, th.dim, Align::Center);
  // D-pad inside the list moves the cursor (and scrolls) instead of focus.
  const ui::Id f = ui.focused();
  const bool in_list = f >= kRow0 && f < kRow0 + kRows;
  if (in_list && n_ > 0 && (ui.act(Act::Up) || ui.act(Act::Down))) {
    const bool up = ui.act(Act::Up);
    if (up && cursor_ == 0) {
      ui.consume();
      ui.focus(kTabsId);
    } else if (up || cursor_ + 1 < n_) {  // Down on the last one goes on to the buttons
      ui.consume();
      set_cursor(cursor_ + (up ? -1 : 1), ui);
    }
  }
  if (th.pixel && n_ > 0) ui::draw_card(p, {4, 34, 312, 168}, false, 0xF8F8F8FFu, 0.4f);
  for (int k = 0; k < kRows && scroll_ + k < n_; ++k) {
    const int c = scroll_ + k;
    const ui::Rect r = row_rect(k);
    const ui::Id id = static_cast<ui::Id>(kRow0 + k);
    const bool was = c == cursor_;
    if (th.pixel) {
      // Mock a7: rows inside one card, the selected one a green capsule.
      const uint32_t item = gs_->bag_item(index_[c]);
      const char* name = item_label(item);
      char q[16];
      std::snprintf(q, sizeof q, "x%d", gs_->bag_quantity(index_[c]));
      if (gs_->is_registered(item) && can_register(item)) draw_registered(p, r.x + r.w - 72, r.y + 8, was);
      const bool divider = k + 1 < kRows && c + 1 < n_ && c + 1 != cursor_;
      const bool hit = pixel_list_row(ui, id, r, was, name ? name : "???", q, divider);
      if (ui.focused() == id) cursor_ = c;
      if (hit && (was || ui.input().act == Act::Confirm) && (go = use_selected()) != Go::Stay)
      return go == Go::Push ? ui::Result::Push : ui::Result::Pop;
      continue;
    }
    const bool hit = ui.button(id, r, "");
    if (ui.focused() == id) cursor_ = c;
    const uint32_t item = gs_->bag_item(index_[c]);
    const char* name = item_label(item);
    p.text(r.x + 8, r.y + 7, name ? name : "???", 0.5f, th.text, Align::Left, 0.55f);
    char q[16];
    std::snprintf(q, sizeof q, "x%d", gs_->bag_quantity(index_[c]));
    p.text(r.x + r.w - 8, r.y + 7, q, 0.5f, th.dim, Align::Right, 0.55f);
    if (gs_->is_registered(item) && can_register(item)) draw_registered(p, r.x + r.w - 72, r.y + 8, false);
    if (c == cursor_) p.rect(r.x, r.y, 3, r.h, th.accent, 0.56f);
    // Tapping the selected row again uses it (A on a row does too).
    if (hit && (was || ui.input().act == Act::Confirm) && (go = use_selected()) != Go::Stay)
      return go == Go::Push ? ui::Result::Push : ui::Result::Pop;
  }
  // Scrollbar.
  if (th.pixel) pixel_scrollbar(p, 302, 40, 156, scroll_, kRows, n_);
  else if (n_ > kRows) {
    const float h = 164.0f * kRows / n_;
    p.rect(300, 36, 10, 164, th.panel, 0.5f);
    p.rect(300, 36 + 164.0f * scroll_ / n_, 10, h, th.dim, 0.51f);
  }

  ui::draw_footer(p, {0, 204, 320, 36});
  ui::Style back;
  back.glyph = "B";
  const bool six = !choosing_ && can_register(selected_item());
  const auto at = [six](int i) { return six ? button_rect_of_six(i) : button_rect(i); };
  if (ui.button(kBackId, choosing_ ? rect_of(8, 208, 96, 28) : at(0), "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    return ui::Result::Pop;
  }
  if (!choosing_) {
    ui::Style sort, give, toss;
    sort.disabled = n_ < 2;
    give.disabled = !can_give(selected_item());
    toss.disabled = !can_toss(selected_item());
    if (ui.button(kSortId, at(1), "Sort", sort)) {
      ui.consume();
      start_ask(Ask::Sort);
      return ui::Result::Stay;
    }
    if (ui.button(kGiveId, at(2), "Give", give) && give_selected() == Go::Push) return ui::Result::Push;
    if (ui.button(kTossId, at(3), "Toss", toss)) {
      ui.consume();
      start_toss();
      return ui::Result::Stay;
    }
    const uint32_t item = selected_item();
    const bool on = gs_->is_registered(item);
    if (six && ui.button(kRegisterId, at(4), on ? "Deselect" : "Register")) gs_->set_registered(item, !on);
  }
  ui::Style use;
  use.primary = true;
  use.disabled = n_ == 0;
  if (ui.button(kUseId, choosing_ ? rect_of(216, 208, 96, 28) : at(six ? 5 : 4), choosing_ ? "Give" : "Use", use) && (go = use_selected()) != Go::Stay)
      return go == Go::Push ? ui::Result::Push : ui::Result::Pop;
  return ui::Result::Stay;
}

void BagScreen::draw_top(ui::Painter& p) {
  if (asking_ != Ask::None) {
    const ui::Theme& t = ui::theme();
    ui::draw_top_sheet(p, 0x101420E0);
    mon::MoveInfo mi;
    char line[96];
    if (asking_ == Ask::Toss) {
      p.text(200, 76, "Is it OK to throw away", 0.6f, t.text, Align::Center, 0.8f);
      p.text(200, 100, question_, 0.6f, t.text, Align::Center, 0.8f);
      return;
    }
    if (asking_ == Ask::Sort)
      std::snprintf(line, sizeof line, "How to sort?");
    else if (asking_ == Ask::Forget)
      std::snprintf(line, sizeof line, "Forget which move for %s?", data_->move(teach_move_, &mi) ? mi.name : "it");
    else if (asking_ == Ask::Reverse || asking_ == Ask::Ability)
      std::snprintf(line, sizeof line, "%s", question_);
    else
      std::snprintf(line, sizeof line, "%s", asking_ == Ask::SwitchItems ? "Would you like to switch the two items?"
                                                                         : mon::medicine_move_prompt(asked_item_));
    p.text(200, 90, line, 0.6f, t.text, Align::Center, 0.8f);
    return;
  }
  const ui::Theme& th = ui::theme();
  ui::draw_top_sheet(p, 0x101420E0);
  const uint32_t item = selected_item();
  if (th.pixel) {
    char title[48];
    std::snprintf(title, sizeof title, "Bag \xC2\xB7 %s", kPocketNames[(pocket_ - 1) % kPockets]);
    ui::draw_top_title(p, title);
    ui::draw_card(p, {8, 30, 384, 120}, false, 0xF8F8F8FFu, 0.75f);
    if (!item || !items_) {
      p.text_ds(200, 82, "No items.", 0.55f, th.dim, 0xD0D0C8FFu, Align::Center, 0.8f);
      return;
    }
    world::ScriptData::ItemInfo info;
    items_->item_info(item, &info);
    const char* name = item_label(item);
    p.text_ds(20, 40, name ? name : "???", 0.6f, th.text, 0xD0D0C8FFu, Align::Left, 0.8f);
    char q[24];
    std::snprintf(q, sizeof q, "x%d", gs_->item_quantity(item));
    p.text_ds(380, 40, q, 0.5f, th.dim, 0xD0D0C8FFu, Align::Right, 0.8f);
    if (item != wrap_item_) {
      wrap_item_ = item;
      wrap_n_ = ui::wrap_text(p, info.description, 0.55f, 356, &wrap_[0][0], kWrapChars, kWrapLines);
    }
    for (int i = 0; i < wrap_n_ && i < 5; ++i)
      p.text_ds(20, 62 + i * 16, wrap_[i], 0.5f, th.text, 0xD0D0C8FFu, Align::Left, 0.8f);
    return;
  }
  p.text(12, 8, kPocketNames[(pocket_ - 1) % kPockets], 0.5f, th.accent, Align::Left, 0.8f);
  if (!item || !items_) {
    p.text(200, 110, "No items.", 0.55f, th.dim, Align::Center, 0.8f);
    return;
  }
  world::ScriptData::ItemInfo info;
  items_->item_info(item, &info);
  const char* name = item_label(item);
  p.text(12, 34, name ? name : "???", 0.8f, th.text, Align::Left, 0.8f);
  char q[24];
  std::snprintf(q, sizeof q, "x%d", gs_->item_quantity(item));
  p.text(388, 40, q, 0.6f, th.dim, Align::Right, 0.8f);
  if (item != wrap_item_) {
    wrap_item_ = item;
    wrap_n_ = ui::wrap_text(p, info.description, 0.55f, 376, &wrap_[0][0], kWrapChars, kWrapLines);
  }
  for (int i = 0; i < wrap_n_; ++i) p.text(12, 80 + i * 20, wrap_[i], 0.55f, th.text, Align::Left, 0.8f);
}

}  // namespace pif::screens
