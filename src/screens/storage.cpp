#include "screens/storage.h"

#include <cstdio>
#include <cstring>

#include "core/symbol.h"
#include "screens/bag.h"
#include "screens/evolution.h"
#include "screens/fusion.h"
#include "screens/keyboard.h"
#include "screens/summary.h"
#include "screens/wallpapers.h"
#include "ui/wrap.h"

namespace pif::screens {

using ui::Act;
using ui::Align;
using Result = world::PokemonStorage::Result;
using world::SortBy;

namespace {
constexpr uint32_t kDnaReverser = symbol_hash("DNAREVERSER"), kInfiniteReversers = symbol_hash("INFINITEREVERSERS");

const char* const kSortLabels[] = {"Number",     "Head number", "Body number", "Species", "Nickname",
                                   "Base stats", "Level",       "Type",        "Date caught", "Reverse", "Shuffle"};
static_assert(sizeof kSortLabels / sizeof *kSortLabels == static_cast<size_t>(SortBy::kCount));

const char* box_title(const world::GameState& gs, int box, char (&out)[world::GameState::kBoxNameBytes]) {
  if (gs.box_names[box][0]) std::snprintf(out, sizeof out, "%s", gs.box_names[box]);
  else std::snprintf(out, sizeof out, "Box %d", box + 1);
  return out;
}
}  // namespace

void StorageScreen::open(world::GameState* gs, const mon::MonData* data, ui::SpriteSource* sprites) {
  gs_ = gs;
  data_ = data;
  sprites_ = sprites;
  st_.attach(gs);
  cur_ = 0;
  mode_ = Mode::Menu;
  anchor_ = -1;
  boxes_ = Boxes::No;
  focused_box_ = -1;
  papering_ = opening_papers_ = false;
  fuse_item_ = 0;
  n_choices_ = 0;
  next_ = nullptr;
  back_ = Back::No;
  msg_.clear();
}

void StorageScreen::enter(ui::Ui& ui) { ui.focus(static_cast<ui::Id>(kCell0 + cur_)); }

const char* StorageScreen::name_of(const mon::Pokemon& p) {
  static char name[mon::kNameBytes];
  mon::Species sp;
  mon::compose(*data_, p.body, p.head, &sp);
  std::snprintf(name, sizeof name, "%s", mon::display_name(p, sp));
  return name;
}

void StorageScreen::ask(const char* fmt, const char* a) {
  std::snprintf(question_, sizeof question_, fmt, a);
  n_choices_ = 0;
  ++serial_;
}

void StorageScreen::choice(const char* label, Do what, int value) {
  if (n_choices_ >= Prompt::kMaxChoices) return;
  labels_[n_choices_] = label;
  does_[n_choices_] = what;
  values_[n_choices_++] = value;
}

void StorageScreen::yes_no(Do yes) {
  choice("Yes", yes);
  choice("No", Do::Nothing);
}

bool StorageScreen::refused(Result r) {
  switch (r) {
    case Result::Done: return false;
    case Result::LastPokemon: msg_.show("That's your last Pok\xC3\xA9mon!"); break;
    case Result::CantPlace: msg_.show("Can't place that there."); break;
    case Result::BoxFull: msg_.show("The Box is full."); break;
    case Result::PartyFull: msg_.show("Your party's full!"); break;
    case Result::Egg: msg_.show("You can't release an Egg."); break;
    case Result::Nothing: break;
  }
  return true;
}

void StorageScreen::change_box(int by) {
  constexpr int kBoxes = world::GameState::kBoxes;
  gs_->current_box = static_cast<uint8_t>((box() + by + kBoxes) % kBoxes);
  anchor_ = -1;
}

// A tap or A on a place.
void StorageScreen::tapped(int c) {
  const world::BoxLoc l = loc(c);
  at_ = l;
  if (st_.group_count()) {
    if (st_.put_many(l) == Result::CantPlace) msg_.show("There's not enough room!");
    return;
  }
  const mon::Pokemon* p = st_.at(l);
  if (fuse_item_) {
    ask(p ? "Select an action" : "Stop fusing?");
    if (p) {
      choice("Fuse", Do::FuseNow);
      choice("Swap", Do::FuseSwap);
    }
    choice("Stop fusing", Do::FuseStop);
    choice(p ? "Cancel" : "Continue", Do::Nothing);
    return;
  }
  if (st_.holding()) {
    refused(st_.put(l));
    return;
  }
  if (mode_ == Mode::Select) {
    if (anchor_ < 0 || (anchor_ < kCells) != (c < kCells)) {
      anchor_ = c;
      return;
    }
    const int base = c < kCells ? 0 : kCells;
    selected_box_ = l.box;
    selected_ = world::PokemonStorage::rectangle(l.box, anchor_ - base, c - base);
    anchor_ = -1;
    if (st_.count(selected_box_, selected_)) open_group_menu();
    return;
  }
  if (!p) return;
  if (mode_ == Mode::Quick) refused(st_.hold(l));
  else open_menu();
}

void StorageScreen::open_menu() {
  const mon::Pokemon& p = *st_.at(at_);
  ask("%s is selected.", name_of(p));
  choice("Move", Do::Move);
  if (links_.summary) choice("Summary", Do::Summary);
  if (links_.fusion && !p.egg()) choice(p.fused() ? "Unfuse" : "Fuse", p.fused() ? Do::Unfuse : Do::Fuse);
  if (links_.evolution && p.fused() && (gs_->item_quantity(kDnaReverser) || gs_->item_quantity(kInfiniteReversers)))
    choice("Reverse", Do::Reverse);
  if (links_.keyboard && !p.egg()) choice("Nickname", Do::Nickname);
  if (at_.box < 0) choice("Store", Do::Store);
  else choice("Withdraw", Do::Withdraw);
  if (links_.bag) choice("Item", Do::Item);
  choice("Release", Do::Release);
  choice("Cancel", Do::Nothing);
}

void StorageScreen::open_box_menu() {
  ask("What do you want to do?");
  choice("Jump to a box", Do::Jump);
  if (st_.box_count(box())) choice("Select all", Do::SelectAll);
  choice("Wallpaper", Do::Wallpaper);
  if (links_.keyboard) choice("Name this box", Do::NameBox);
  choice("Cancel", Do::Nothing);
}

void StorageScreen::open_group_menu() {
  char n[8];
  std::snprintf(n, sizeof n, "%d", st_.count(selected_box_, selected_));
  ask("Selected %s Pok\xC3\xA9mon.", n);
  choice("Move", Do::GroupMove);
  choice("Sort", Do::GroupSort);
  choice("Release", Do::GroupRelease);
  choice("Cancel", Do::Nothing);
}

void StorageScreen::put_back() {
  fuse_item_ = 0;
  st_.cancel();
  st_.cancel_many();
}

bool StorageScreen::push(ui::Screen* s, Back back) {
  next_ = s;
  back_ = back;
  return true;
}

bool StorageScreen::act(Do what, int value) {
  mon::Pokemon* p = st_.edit(at_);
  char text[160], count[8];
  switch (what) {
    case Do::Nothing: break;
    case Do::Move: refused(st_.hold(at_)); break;
    case Do::Summary:
      if (at_.box < 0) {
        links_.summary->open(data_, &gs_->party, sprites_, at_.slot, gs_->player_name, gs_->trainer_id);
        return push(links_.summary, Back::No);
      }
      shown_ = mon::Party{};
      shown_.add(*p);
      links_.summary->open(data_, &shown_, sprites_, 0, gs_->player_name, gs_->trainer_id);
      return push(links_.summary, Back::Summary);
    case Do::Fuse:
    case Do::Unfuse: {
      if (what == Do::Fuse && p->hp == 0) {
        msg_.show("A fainted Pok\xC3\xA9mon cannot be fused!");
        break;
      }
      const int n = FusionScreen::owned_splicers(*gs_, splicers_);
      if (!n) {
        msg_.show("You have no fusion items available.");
        break;
      }
      const bool unfuse = what == Do::Unfuse;
      ask("Use which splicers?");
      for (int i = 0; i < n; ++i) {
        const char* name = data_->item_name(data_->item_number(splicers_[i]));
        std::snprintf(splicer_labels_[i], sizeof splicer_labels_[i], "%.20s (%d)", name, gs_->item_quantity(splicers_[i]));
        choice(splicer_labels_[i], Do::Splicers, unfuse ? i + 3 : i);
      }
      choice("Cancel", Do::Nothing);
      break;
    }
    case Do::Splicers:
      if (value >= 3) {
        if (!links_.fusion->open_unfuse(data_, gs_, splicers_[value - 3], sprites_, p)) break;
        return push(links_.fusion, Back::No);
      }
      if (refused(st_.hold(at_))) break;
      fuse_item_ = splicers_[value];
      msg_.show("Select a Pok\xC3\xA9mon to fuse it with");
      break;
    case Do::FuseNow:
      if (p->fused() || p->egg() || p->hp == 0) {
        msg_.show(p->fused() ? "This Pok\xC3\xA9mon is already fused!"
                  : p->egg() ? "It's impossible to fuse an egg!"
                             : "A fainted Pok\xC3\xA9mon cannot be fused!");
        break;
      }
      if (!links_.fusion->open_pair(data_, gs_, fuse_item_, sprites_, *p, st_.held())) break;
      return push(links_.fusion, Back::Fusion);
    case Do::FuseSwap:
      if (p->fused() || p->egg() || p->hp == 0) msg_.show("It won't have any effect.");
      else refused(st_.put(at_));
      break;
    case Do::FuseStop: put_back(); break;
    case Do::Reverse:
      ask("Should %s be reversed?", name_of(*p));
      yes_no(Do::ReverseYes);
      break;
    case Do::ReverseYes:
      if (!links_.evolution->open_reverse(data_, p, sprites_, links_.dex)) break;
      if (!gs_->item_quantity(kInfiniteReversers)) gs_->add_item(kDnaReverser, -1);
      return push(links_.evolution, Back::No);
    case Do::Nickname: {
      mon::Species sp;
      mon::compose(*data_, p->body, p->head, &sp);
      links_.keyboard->open_nickname(sp.name, p->nickname);
      return push(links_.keyboard, Back::Nickname);
    }
    case Do::Store: boxes_ = Boxes::Deposit; break;
    case Do::Withdraw: refused(st_.withdraw(at_)); break;
    case Do::Item:
      if (p->egg()) {
        msg_.show("Eggs can't hold items.");
      } else if (p->item) {
        ask("Take this %s?", data_->item_name(p->item));
        yes_no(Do::TakeItem);
      } else {
        links_.bag->open(gs_, links_.items, data_, nullptr, sprites_);
        links_.bag->choose_to_give();
        return push(links_.bag, Back::Item);
      }
      break;
    case Do::TakeItem: {
      const char* name = data_->item_name(p->item);
      const bool ok = gs_->add_item(data_->item_hash(p->item), 1);
      std::snprintf(text, sizeof text, ok ? "Took the %s." : "Can't store the %s.", name);
      if (ok) p->item = 0;
      msg_.show(text);
      break;
    }
    case Do::Release:
      if (refused(st_.check_release(at_))) break;
      ask("Release %s?", name_of(*p));
      choice("No", Do::Nothing);
      choice("Yes", Do::ReleaseYes);
      break;
    case Do::ReleaseYes: {
      const char* name = name_of(*p);
      std::snprintf(text, sizeof text, "%s was released. Bye-bye, %s!", name, name);
      if (!refused(st_.release(at_))) msg_.show(text);
      break;
    }
    case Do::GroupMove: refused(st_.hold_many(selected_box_, selected_)); break;
    case Do::GroupSort:
      ask("Sort selected Pok\xC3\xA9mon how?");
      for (int i = 0; i < static_cast<int>(SortBy::kCount); ++i) choice(kSortLabels[i], Do::SortBy, i);
      choice("Cancel", Do::Nothing);
      break;
    case Do::SortBy: {
      sort_ = static_cast<SortBy>(value);
      if (sort_ == SortBy::Reverse || sort_ == SortBy::Shuffle) return act(Do::SortUp, 0);
      const bool words = sort_ == SortBy::Species || sort_ == SortBy::Name || sort_ == SortBy::Type;
      ask("Sort order?");
      const bool date = sort_ == SortBy::Date;
      choice(words ? "A to Z" : date ? "Oldest to newest" : "Lowest to highest", Do::SortUp);
      choice(words ? "Z to A" : date ? "Newest to oldest" : "Highest to lowest", Do::SortDown);
      choice("Cancel", Do::Nothing);
      break;
    }
    case Do::SortUp:
    case Do::SortDown: st_.sort(*data_, selected_box_, selected_, sort_, what == Do::SortDown); break;
    case Do::GroupRelease:
    case Do::GroupReleaseSure:
      std::snprintf(count, sizeof count, "%d", st_.count(selected_box_, selected_));
      ask(what == Do::GroupRelease ? "Release %s Pok\xC3\xA9mon?"
                                   : "The %s Pok\xC3\xA9mon will be lost forever. Release them?",
          count);
      choice("No", Do::Nothing);
      choice("Yes", what == Do::GroupRelease ? Do::GroupReleaseSure : Do::GroupReleaseYes);
      break;
    case Do::GroupReleaseYes:
      if (!refused(st_.release_many(selected_box_, selected_))) msg_.show("The Pok\xC3\xA9mon were released. Bye-bye!");
      break;
    case Do::Jump: boxes_ = Boxes::Jump; break;
    case Do::SelectAll:
      selected_box_ = box();
      selected_ = world::PokemonStorage::rectangle(box(), 0, kCells - 1);
      open_group_menu();
      break;
    case Do::Wallpaper: papering_ = opening_papers_ = true; break;
    case Do::NameBox: {
      char title[world::GameState::kBoxNameBytes];
      links_.keyboard->open("Box name?", box_title(*gs_, box(), title), 0, world::GameState::kMaxBoxName);
      return push(links_.keyboard, Back::BoxName);
    }
  }
  return false;
}

// A screen the PC opened has closed.
void StorageScreen::returned() {
  const Back back = back_;
  back_ = Back::No;
  mon::Pokemon* p = st_.edit(at_);
  switch (back) {
    case Back::No: break;
    case Back::Summary:
      if (p) *p = shown_.mons[0];  // another of its sprites
      gs_->touch();
      break;
    case Back::Nickname: {
      if (!p || !links_.keyboard->finished()) break;
      mon::Species sp;
      mon::compose(*data_, p->body, p->head, &sp);
      mon::set_nickname(p, sp, links_.keyboard->text());
      gs_->touch();
      break;
    }
    case Back::BoxName: {
      if (!links_.keyboard->finished()) break;
      char usual[16];
      std::snprintf(usual, sizeof usual, "Box %d", box() + 1);
      const char* name = links_.keyboard->text();
      std::snprintf(gs_->box_names[box()], sizeof gs_->box_names[0], "%.20s", std::strcmp(name, usual) ? name : "");
      gs_->touch();
      break;
    }
    case Back::Fusion:
      if (!p || !links_.fusion->finished()) break;
      *p = links_.fusion->result();
      st_.release(at_);  // the one in hand is part of it now
      fuse_item_ = 0;
      break;
    case Back::Item: {
      const uint32_t item = links_.bag->chosen_item();
      if (!p || !item || !gs_->add_item(item, -1)) break;
      p->item = data_->item_number(item);
      char text[96];
      std::snprintf(text, sizeof text, "%s is now being held.", data_->item_name(p->item));
      msg_.show(text);
      break;
    }
  }
}

// All 40 boxes with how full they are: to jump to one or to store into it.
void StorageScreen::update_boxes(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  const bool deposit = boxes_ == Boxes::Deposit;
  ui::ground_text(p, 160, 8, deposit ? "Deposit in which Box?" : "Jump to which Box?", 0.5f, th.text, Align::Center, 0.3f);
  if (focused_box_ < 0) ui.focus(static_cast<ui::Id>(kBox0 + box()));
  const int f = static_cast<int>(ui.focused()) - kBox0;
  focused_box_ = f >= 0 && f < world::GameState::kBoxes ? f : box();
  int hit = -1;
  for (int i = 0; i < world::GameState::kBoxes; ++i) {
    const ui::Rect r = box_rect(i);
    ui::Style s;
    s.primary = i == box();
    if (ui.button(static_cast<ui::Id>(kBox0 + i), r, "", s)) hit = i;
    char t[8];
    std::snprintf(t, sizeof t, "%d", i + 1);
    p.text(r.x + r.w / 2, r.y + 3, t, 0.45f, th.text, Align::Center, 0.55f);
    const int n = st_.box_count(i);
    std::snprintf(t, sizeof t, "%d/%d", n, kCells);
    p.text(r.x + r.w / 2, r.y + 18, t, 0.3f, n == kCells ? th.danger : th.dim, Align::Center, 0.55f);
  }
  ui::draw_footer(p, {0, 204, 320, 36});
  ui::Style back;
  back.glyph = "B";
  if (ui.button(kBackId, rect_of(8, 208, 96, 28), "Cancel", back) || ui.act(Act::Cancel)) {
    ui.consume();
    boxes_ = Boxes::No;
  } else if (hit >= 0) {
    if (deposit && refused(st_.store(at_, hit))) return;
    if (!deposit) gs_->current_box = static_cast<uint8_t>(hit);
    boxes_ = Boxes::No;
  }
  if (boxes_ != Boxes::No) return;
  focused_box_ = -1;
  enter(ui);
}

// "Pick the wallpaper.": the basic ones and those won in the lottery.
void StorageScreen::open_papers(ui::Ui& ui) {
  opening_papers_ = false;
  paper_n_ = 0;
  papers_.reset();
  int now = 0;
  for (int i = 0; i < world::GameState::kWallpapers; ++i) {
    if (!gs_->has_wallpaper(i)) continue;
    if (i == gs_->wallpaper(box())) now = paper_n_;
    paper_[paper_n_++] = static_cast<uint8_t>(i);
  }
  papers_.set(now, paper_n_);
  papers_.focus(ui, kPaper0);
}

void StorageScreen::update_papers(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  ui::ground_text(p, 8, 9, "Pick the wallpaper.", 0.5f, ui::theme().accent);
  int pick = papers_.update(ui, kPaper0, paper_n_, 0, [&](int i, const char** left, const char** right) {
    *left = kWallpaperNames[paper_[i]];
    if (paper_[i] == gs_->wallpaper(box())) *right = "In use";
  });
  ui::draw_footer(p, {0, 204, 320, 36});
  ui::Style back, use;
  back.glyph = "B";
  use.primary = true;
  const bool cancel = ui.button(kBackId, rect_of(8, 208, 96, 28), "Cancel", back) || ui.act(Act::Cancel);
  if (ui.button(kPickId, rect_of(216, 208, 96, 28), "Pick", use)) pick = papers_.cursor();
  if (!cancel && pick < 0) return;
  ui.consume();
  if (!cancel) gs_->box_papers[box()] = static_cast<uint8_t>(paper_[pick] + 1);
  papering_ = false;
  enter(ui);
}

void StorageScreen::move_cursor(int dx, int dy) {
  if (cur_ < kCells) {
    int col = cur_ % kCols, row = cur_ / kCols;
    if (dx > 0 && col == kCols - 1) {
      cur_ = kCells + (row < kPartyCells ? row : kPartyCells - 1);
      return;
    }
    col = (col + dx + kCols) % kCols;
    row = (row + dy + kRows) % kRows;
    cur_ = row * kCols + col;
  } else {
    int i = cur_ - kCells;
    if (dx < 0) {
      cur_ = (i < kRows ? i : kRows - 1) * kCols + kCols - 1;
      return;
    }
    if (dx > 0) return;
    cur_ = kCells + (i + dy + kPartyCells) % kPartyCells;
  }
}

ui::Result StorageScreen::update(ui::Ui& ui) {
  ui::Painter& p = ui.painter();
  const ui::Theme& th = ui::theme();
  if (!gs_ || !data_) return ui::Result::Pop;
  if (back_ != Back::No) returned();
  ui::draw_ground(p, {0, 0, 320, 240});
  if (msg_.active()) {
    msg_.update(ui);
    return ui::Result::Stay;
  }
  if (n_choices_) {
    Prompt ask;
    ask.mode = Prompt::Mode::Choices;
    ask.serial = serial_;
    ask.count = n_choices_;
    for (int i = 0; i < n_choices_; ++i) {
      ask.choices[i] = labels_[i];
      if (does_[i] == Do::Nothing) ask.cancel_value = i;
    }
    const PromptResult r = panel_.update(ui, ask);
    if (r.kind != PromptResult::Kind::Choose) return ui::Result::Stay;
    ui.consume();
    n_choices_ = 0;
    ui.focus(static_cast<ui::Id>(kCell0 + cur_));
    return act(does_[r.value], values_[r.value]) ? ui::Result::Push : ui::Result::Stay;
  }
  if (boxes_ != Boxes::No) {
    update_boxes(ui);
    return ui::Result::Stay;
  }
  if (papering_) {
    if (opening_papers_) open_papers(ui);
    update_papers(ui);
    return ui::Result::Stay;
  }

  // Box header.
  bool prev = ui.button(kPrevId, rect_of(4, 2, 36, 26), "<");
  bool next = ui.button(kNextId, rect_of(280, 2, 36, 26), ">");
  if (ui.act(Act::PrevPage)) prev = true, ui.consume();
  if (ui.act(Act::NextPage)) next = true, ui.consume();
  const ui::Swipe swipe = ui.swipe(rect_of(0, 30, 258, 168));
  if (prev || swipe == ui::Swipe::Right) change_box(-1);
  if (next || swipe == ui::Swipe::Left) change_box(1);
  char name[world::GameState::kBoxNameBytes], title[48];
  std::snprintf(title, sizeof title, "%s  (%d/%d)", box_title(*gs_, box(), name), st_.box_count(box()), kCells);
  ui::Style title_style;
  title_style.glyph = "X";
  if (ui.button(kTitleId, rect_of(44, 2, 232, 26), title, title_style) || ui.act(Act::Alt)) {
    ui.consume();
    anchor_ = -1;
    if (holding()) boxes_ = Boxes::Jump;
    else open_box_menu();
    return ui::Result::Stay;
  }
  if (th.pixel) {  // mock a11: the box and the party column on cards
    ui::draw_card(p, {1, 29, 258, 168}, false, ui::theme().panel_lo, 0.2f);
    ui::draw_card(p, {259, 29, 60, 168}, false, ui::theme().panel_lo, 0.2f);
  }

  // D-pad moves the cursor over the box and the party column.
  int dx = 0, dy = 0;
  if (ui.act(Act::Left)) dx = -1;
  else if (ui.act(Act::Right)) dx = 1;
  else if (ui.act(Act::Up)) dy = -1;
  else if (ui.act(Act::Down)) dy = 1;
  if (dx || dy) {
    ui.consume();
    move_cursor(dx, dy);
  }
  bool confirm = ui.act(Act::Confirm);
  if (confirm) ui.consume();

  // The places a second tap would select.
  uint32_t marked = 0;
  const int side = cur_ < kCells ? 0 : kCells;
  if (anchor_ >= 0 && (anchor_ < kCells) == (cur_ < kCells))
    marked = world::PokemonStorage::rectangle(loc(cur_).box, anchor_ - side, cur_ - side);
  const bool papered = th.pixel && p.wallpaper(gs_->wallpaper(box()), false, 4, 32, 0.22f);
  int reads = 4;  // new sprites per frame, so changing box doesn't stall
  auto cell = [&](int c, ui::Rect r) {
    const ui::Id id = static_cast<ui::Id>(c < kCells ? kCell0 + c : kParty0 + (c - kCells));
    ui::Style plain;
    if (papered && c < kCells && c != cur_) {  // the wallpaper shows through
      plain.ghost = true;
      p.rect(r.x + 1, r.y, r.w - 2, r.h, 0xF8F8F888u, 0.3f);
      p.rect(r.x, r.y + 1, 1, r.h - 2, 0xF8F8F888u, 0.3f);
      p.rect(r.x + r.w - 1, r.y + 1, 1, r.h - 2, 0xF8F8F888u, 0.3f);
    }
    if (ui.button(id, r, "", plain)) {
      cur_ = c;
      confirm = true;
    }
    if (c >= side && c < side + kCells && (c < kCells) == (cur_ < kCells) && (marked >> (c - side) & 1))
      p.outline(r.x, r.y, r.w, r.h, 2, th.primary, 0.59f);
    if (th.pixel) {
      if (const mon::Pokemon* m = st_.at(loc(c))) {
        const uint16_t body = mon::art_body(*m), head = mon::art_head(*m);
        const uint8_t pick = mon::art_pick(*m), shiny = mon::art_shiny(*m);
        const bool show = sprites_ && (sprites_->loaded(body, head, pick, shiny) || reads-- > 0);
        const int h = show ? sprites_->battler(body, head, pick, shiny) : -1;
        if (h >= 0) draw_battler_icon(p, sprites_, h, r.x + 2, r.y + 2, r.w - 4, r.h - 4, 0.55f);
        char lv[8];
        std::snprintf(lv, sizeof lv, m->egg() ? "Egg" : "Lv%u", m->level);
        p.text_ds(r.x + r.w - 3, r.y + r.h - 12, lv, 0.3f, m->hp > 0 ? th.text : th.danger, th.shadow ? 0xFFFFFFFFu : 0, Align::Right,
                  0.57f);
      }
      if (c == cur_ && holding()) p.outline(r.x + 2, r.y + 2, r.w - 4, r.h - 4, 1, th.primary, 0.58f);
      return;
    }
    if (const mon::Pokemon* m = st_.at(loc(c))) {
      mon::Species sp;
      mon::compose(*data_, m->body, m->head, &sp);
      char name[12];
      std::snprintf(name, sizeof name, "%.6s", mon::display_name(*m, sp));
      p.text(r.x + r.w / 2, r.y + 2, name, 0.34f, m->hp > 0 ? th.text : th.dim, Align::Center, 0.55f);
      char lv[8];
      std::snprintf(lv, sizeof lv, m->egg() ? "" : "Lv%u", m->level);
      p.text(r.x + r.w / 2, r.y + r.h - 13, lv, 0.3f, th.dim, Align::Center, 0.55f);
    }
    if (c == cur_) p.outline(r.x, r.y, r.w, r.h, 2, holding() ? th.primary : th.accent, 0.58f);
  };
  for (int i = 0; i < kCells; ++i) cell(i, cell_rect(i));
  if (!th.pixel) p.text(289, 20, "Party", 0.32f, th.dim, Align::Center, 0.3f);
  for (int i = 0; i < kPartyCells; ++i) cell(kCells + i, party_rect(i));
  ui.focus(static_cast<ui::Id>(cur_ < kCells ? kCell0 + cur_ : kParty0 + (cur_ - kCells)));
  if (confirm) tapped(cur_);
  if (n_choices_) return ui::Result::Stay;

  ui::draw_footer(p, {0, 204, 320, 36});
  ui::Style back;
  back.glyph = "B";
  if (ui.button(kBackId, rect_of(8, 208, 96, 28), holding() ? "Put back" : "Back", back) || ui.act(Act::Cancel)) {
    ui.consume();
    if (holding()) put_back();
    else if (anchor_ >= 0) anchor_ = -1;
    else return ui::Result::Pop;
    return ui::Result::Stay;
  }
  if (holding()) {
    char line[64];
    if (st_.group_count()) std::snprintf(line, sizeof line, "Holding %d Pok\xC3\xA9mon", st_.group_count());
    else std::snprintf(line, sizeof line, fuse_item_ ? "Fuse %s with..." : "Holding %s", name_of(st_.held()));
    ui::ground_text(p, 212, 214, line, 0.45f, th.accent, Align::Center, 0.3f);
    return ui::Result::Stay;
  }
  static const char* const kModes[] = {"Tap: menu", "Tap: pick up", "Tap: select"};
  ui::Style mode;
  mode.glyph = "Y";
  if (ui.button(kModeId, rect_of(152, 208, 160, 28), kModes[static_cast<int>(mode_)], mode) || ui.act(Act::Aux)) {
    ui.consume();
    mode_ = static_cast<Mode>((static_cast<int>(mode_) + 1) % 3);
    anchor_ = -1;
  }
  return ui::Result::Stay;
}

// Mock a11: title bar, the sprite on a card, the details on a second card.
void StorageScreen::draw_top_pixel(ui::Painter& p, const mon::Pokemon* m) {
  const ui::Theme& th = ui::theme();
  const uint32_t kSh = ui::theme().shadow;
  char line[48], box_name[world::GameState::kBoxNameBytes];
  int shown = box();
  if (boxes_ != Boxes::No && focused_box_ >= 0) shown = focused_box_;
  std::snprintf(line, sizeof line, "Bill's PC \xC2\xB7 %s", box_title(*gs_, shown, box_name));
  ui::draw_top_title(p, line);
  if (papering_ && !opening_papers_) {
    ui::draw_card(p, {110, 34, 180, 166}, false, ui::theme().panel, 0.72f);
    p.wallpaper(paper_[papers_.cursor()], true, 119, 43, 0.8f);
    ui::draw_card(p, {110, 206, 180, 26}, false, ui::theme().panel, 0.72f);
    p.text_ds(200, 212, kWallpaperNames[paper_[papers_.cursor()]], 0.5f, th.text, kSh, Align::Center, 0.8f);
    return;
  }
  ui::draw_picture_frame(p, {4, 26, 200, 200}, 0.72f);
  ui::draw_card(p, {212, 26, 184, 132}, false, ui::theme().panel, 0.72f);
  if (!m || !data_) {
    if (th.look == ui::Look::JohtoTouch) p.text_ds(104, 120, "Empty", 0.55f, 0xFFFFFFFFu, 0x28405CFFu, Align::Center, 0.8f);
    else p.text_ds(104, 120, "Empty", 0.55f, th.dim, kSh, Align::Center, 0.8f);
    return;
  }
  mon::Species sp;
  mon::compose(*data_, m->body, m->head, &sp);
  if (sprites_) {
    const int h = mon_picture(sprites_, *m);
    if (h >= 0) p.battler(h, 8, 30, 2.0f, false, 0.75f);
    draw_sprite_credit(p, sprites_, mon::art_body(*m), mon::art_head(*m), mon::art_pick(*m), 104, 228, Align::Center, 0.8f);
  }
  p.text_ds(224, 36, mon::display_name(*m, sp), 0.6f, th.text, kSh, Align::Left, 0.8f);
  if (m->egg()) {
    draw_egg_state(p, *m, 224, 62);
    return;
  }
  struct Row {
    const char* label;
    char value[32];
  } rows[5];
  rows[0].label = "Level";
  std::snprintf(rows[0].value, sizeof rows[0].value, "%u", m->level);
  rows[1].label = "HP";
  std::snprintf(rows[1].value, sizeof rows[1].value, "%d/%d", m->hp, m->stats[mon::kHp]);
  rows[2].label = "Type";
  std::snprintf(rows[2].value, sizeof rows[2].value, "%s%s%s", data_->type_name(sp.type1), sp.type2 != sp.type1 ? "/" : "",
                sp.type2 != sp.type1 ? data_->type_name(sp.type2) : "");
  rows[3].label = "Item";
  std::snprintf(rows[3].value, sizeof rows[3].value, "%.31s", m->item ? data_->item_name(m->item) : "-");
  rows[4].label = holding() ? "Holding" : "";
  rows[4].value[0] = 0;
  if (st_.group_count()) std::snprintf(rows[4].value, sizeof rows[4].value, "%d Pok\xC3\xA9mon", st_.group_count());
  for (int i = 0; i < 5; ++i) {
    const int y = 58 + i * 20;
    if (i > 0) p.rect(222, y - 3, 164, 1, ui::theme().divider, 0.78f);
    p.text_ds(224, y, rows[i].label, 0.45f, i == 4 ? th.primary : th.dim, kSh, Align::Left, 0.8f);
    p.text_ds(384, y, rows[i].value, 0.45f, th.text, kSh, Align::Right, 0.8f);
  }
}

void StorageScreen::draw_top(ui::Painter& p) {
  const ui::Theme& th = ui::theme();
  ui::draw_top_sheet(p, 0x101420E0);
  if (!gs_) return;
  const mon::Pokemon* m = st_.group_count() ? &st_.group(0) : st_.holding() ? &st_.held() : st_.at(loc(cur_));
  if (n_choices_ && question_[0]) {
    char lines[2][96];
    top_message(p, lines, ui::wrap_text(p, question_, 0.5f, 376, &lines[0][0], 96, 2), 0.86f);
  }
  if (th.pixel) return draw_top_pixel(p, m);
  p.text(12, 8, "Bill's PC", 0.5f, th.accent, Align::Left, 0.8f);
  if (!m || !data_) {
    p.text(200, 110, "Empty", 0.55f, th.dim, Align::Center, 0.8f);
    return;
  }
  mon::Species sp;
  mon::compose(*data_, m->body, m->head, &sp);
  if (sprites_) {
    const int h = mon_picture(sprites_, *m);
    if (h >= 0) p.battler(h, 4, 32, 2.0f, false, 0.75f);
    draw_sprite_credit(p, sprites_, mon::art_body(*m), mon::art_head(*m), mon::art_pick(*m), 100, 226, Align::Center, 0.8f);
  }
  p.text(200, 48, mon::display_name(*m, sp), 0.8f, th.text, Align::Left, 0.8f);
  if (m->egg()) {
    draw_egg_state(p, *m, 212, 84);
    return;
  }
  char line[48];
  std::snprintf(line, sizeof line, "Lv. %u", m->level);
  p.text(200, 80, line, 0.55f, th.dim, Align::Left, 0.8f);
  std::snprintf(line, sizeof line, "HP %d/%d", m->hp, m->stats[mon::kHp]);
  p.text(200, 104, line, 0.55f, th.text, Align::Left, 0.8f);
  if (m->item) p.text(200, 128, data_->item_name(m->item), 0.5f, th.dim, Align::Left, 0.8f);
  if (holding()) p.text(200, 152, "Holding", 0.5f, th.accent, Align::Left, 0.8f);
}

}  // namespace pif::screens
