# TOUCH_UI — the bottom screen as a touch panel

Design for every bottom-screen UI from M5 to M7, and the small widget layer they share. Nothing here is built yet. Mockups are in `docs/touch_ui/` (schematic: grey boxes stand in for sprites; regenerate with `python3 docs/touch_ui/mockups.py`).

## 1. The idea in one paragraph

The top screen shows **what is happening**: the map, the battle, the Pokémon you are looking at. The bottom screen shows **what you can do about it**, as big touch targets, and the details you would otherwise page through. Menus never cover the top screen; instead, whatever the bottom screen has focused is shown large on top (the summary sprite, the bag item, the fusion preview). Every touch action has a button equivalent and every button action is visible on the bottom screen, so the game plays the same with a stylus, a thumb, or no touch at all.

This extends FEASIBILITY §1 and D-005 (dialogue on top, choices and menus on the bottom).

## 2. Rules

1. **Two screens, two jobs.** Top = scene and inspector. Bottom = controls, lists, details. Nothing is shown twice.
2. **Button parity.** Every screen is fully usable with the D-pad and buttons. Every touch target has a focus position in a D-pad graph (§7.4). Soft buttons show their physical button as a small glyph (`B`, `Y`, `START`) so players learn the mapping.
3. **Focus is always visible** as a 2 px accent outline. Touching moves focus to what was touched, so switching between stylus and buttons never loses your place.
4. **Press shows immediately, release activates.** A target highlights on the frame the stylus lands. It activates when the stylus lifts inside it; sliding out cancels. No hold-to-confirm, no input lockouts during transitions: input during a transition goes to the screen being entered.
5. **Big targets.** On the New 3DS bottom screen a pixel is about 0.19 mm (0.21 mm on the XL). Primary actions are at least 48×40 px (about 9×8 mm, thumb-sized). Everything else is at least 32×28 px (stylus-comfortable, thumb-possible). Never smaller than 24×24 px; at least 4 px between targets.
6. **Gestures are shortcuts, never the only way.** Swipe and drag always have a tap or button path too.
7. **Upstream behaviour wins on game rules.** The UI changes how you reach an action, never what it does: same confirms, same cancel rules, same order of messages.

## 3. Screen map

```
                  ┌──────────── Overworld dock (always there while walking) ───────────┐
                  │  Pokémon → Party → Summary | Switch | Item | Fuse with… | Unfuse   │
 Overworld  ──────┤  Bag     → pocket list → Use / Give / Toss / Register              │
 (walking)        │  Fuse    → Fusion (DNA Splicers)                                   │
                  │  Save    → Save card                                               │
                  │  More    → Trainer card, Pokédex-lite, Options                     │
                  └────────────────────────────────────────────────────────────────────┘
 Event running:   bottom shows "tap to continue" / Choices / Yes-No / Number / Keyboard
 Battle:          Command → Fight (moves) | Bag (battle pockets) | Pokémon (party) | Run
 Shops, PC:       Mart list + quantity | PC-lite box grid
```

Screens form a stack on the bottom screen (push on drill-down, pop on Back/B). Event-driven screens (choices, keyboard) are pushed by the world and popped when the event gets its answer.

## 4. Layout grid (bottom screen, 320×240)

| Band | y | Use |
|---|---|---|
| Header | 0–24 | Title in accent colour, context on the right (time, badge count, "pick head and body"). Tab bars replace it (0–32) on tabbed screens. |
| Content | 24–208 | The screen's body. Lists, grids, cards. |
| Footer | 208–240 | Soft buttons, 24 px tall inside the 32 px band: Back on the far left, the primary action on the far right (filled), secondary actions between. |

Margins 4–8 px. Content uses a 4 px grid. Screens with no footer (overworld dock, battle command) put their big targets in the bottom band, where thumbs rest.

## 5. Screens

Coordinates are in bottom-screen pixels (x, y, w, h).

### 5.1 Overworld (M7, with a minimal version earlier) — `overworld.png`

![overworld](touch_ui/overworld.png)

- **Header:** map name, badges, in-game clock.
- **Party strip** (6 × 48×48 at y 28): icon, HP bar, level. Tap = that Pokémon's summary. Drag one onto another = swap order (same as the party screen).
- **Minimap** (6, 80, 308, 88): what M2 already draws, with the player dot. Tap = full-map overlay on the bottom screen (pan by drag); later, tap a town to see its name.
- **Dock** (5 × 58×58 at y 176): Pokémon, Bag, Fuse (only once the player has DNA Splicers; otherwise Trainer card), Save, More.
- **Buttons:** X focuses the dock with Pokémon selected (X is the menu button in the DS-era games). D-pad moves along the dock, A opens, B gives control back to walking. While the dock has focus the player does not move.
- **While an event runs** the dock is disabled (upstream also blocks the menu then) and dimmed. When a message waits for A, the whole bottom screen is one "tap to continue" target with a ▼ indicator.
- **The world keeps running** when only the dock is focused; opening any dock screen pauses the overworld exactly where upstream's pause menu would.

### 5.2 Event choices, Yes/No, numbers — `choice.png`

![choice](touch_ui/choice.png)

Today (M4) choices draw on the top screen next to the message box. They move to the bottom:

- **Yes/No** (2 choices): two 148×96 buttons side by side. The cancel choice gets the `B` glyph.
- **3–4 choices:** one 304×36 row each, stacked from y 40.
- **5–8 choices:** two columns of 148×36.
- **Number input** (`Input Number`, quantities): one digit column per digit, each with ▲/▼ buttons (32×28) above and below; drag a digit up/down to roll it. D-pad as upstream.
- The message box on top stays exactly as it is now. `MessageBox` keeps the text and reveal logic and hands choices to the bottom screen (§8.1).

### 5.3 Summary (M5) — `summary.png`

![summary](touch_ui/summary.png)

- **Top:** the battler sprite at 2× (96 px → 192 px, nearest-neighbour, integer so it stays crisp), name, level, gender, type chips; for fusions, small head and body icons with species names. This is the screen that shows off fusions, so the sprite gets the big screen.
- **Bottom tabs** (4 × 80×32): Info (trainer, ID, nature, ability, item, EXP bar), Stats (six bars, nature up/down tinted), Moves, Fusion (what came from the head and what came from the body; hidden for unfused Pokémon).
- **Moves tab:** 4 rows of 304×40 (type chip, name, PP). Tap a row = its description, power, accuracy and category appear on the top screen in place of the type chips. Drag a row onto another = reorder (buttons: A on a row, A on another).
- **Switch Pokémon:** L/R, the ◀ ▶ footer buttons, or swipe up/down on the content. **Switch tab:** tap a tab, D-pad left/right, or swipe left/right on the content.
- **Footer:** ◀ (L), ▶ (R), Back (B).

**M5 scope:** this screen plus the widget core (§7) it needs. It reads the party built by M5's Pokémon code.

### 5.4 Battle (M6) — `battle_command.png`, `battle_moves.png`

![command](touch_ui/battle_command.png)

![moves](touch_ui/battle_moves.png)

- **Top:** the battle scene only: both battlers at 96 px, HP boxes, the battle message line. No menus on top at all.
- **Command panel:** FIGHT (8, 8, 304, 112), Bag and Pokémon (148×60 each), Run (96×38). In wild battles, when the player has balls, a quick-throw button (200×38) uses the last ball thrown (Y). The cursor starts on FIGHT. B behaves as upstream's command menu.
- **Moves:** 2×2 buttons of 148×78, coloured by type: name, type chip, PP (red at ≤ 1/4). Tap = use. A disabled or 0 PP move greys out and tapping it shows upstream's message. An "effectiveness" line appears only for species the player has already seen (setting, default on; matches nothing upstream does, so it can be turned off). Info (Y) toggles a details strip (power, accuracy, category, effect) for the focused move. Back (B).
- **Pokémon:** the party grid from §5.5, with Shift/Summary/Cancel actions.
- **Bag:** the bag from §5.7 restricted to battle pockets (Meds, Balls, Battle items).
- **Messages:** tap anywhere on the bottom screen advances the battle text (as A does). The command panel greys out while messages play.
- **Learning a move, evolution prompts, nicknaming a catch:** reuse the moves list, Yes/No and keyboard screens.
- **Built in M6d** (`screens::BattleScreen`, `screens::EvolutionScreen`): command panel, moves (with the Info strip), party (tap a Pokémon to switch; no Summary action yet), balls only in the Bag (D-040), Yes/No, forget-a-move. The quick-throw button sits beside Run (Run 96×38 at x 8, quick throw 200×38 at x 112; Run alone is centred). B on the command panel first moves the cursor to Run, then runs, as upstream's command window does. The top screen draws the battlers (the player's mirrored: IF has no back sprites), the HP boxes, the ability banner and the message line over a plain sky and ground (battlebacks not exported yet).

- **Built in M7:** the dock (`screens::DockPanel`: header, party strip, minimap, Pokémon / Bag / Save at 96×58 on a 104 px pitch; X focuses it, B leaves), the party (`screens::PartyScreen`: 2×3 cards of 148×56, action sheet Summary / Switch / Cancel in the footer, Choose mode for items and the team-full swap; no drag yet), the bag (`screens::BagScreen`: 8 pocket tabs of 40 px, five 284×31 rows, scrollbar, swipe left/right for pockets and up/down for pages, L/R, tap the selected row or A to use), the save card and the Continue / New Game screen (`screens/save_menu.h`), and the keyboard (`screens::KeyboardScreen`: digits + QWERTY, keys 28×30 on a 30 px pitch, Shift / Space / Del (B) / OK (START)). Messages from menus ("Kabusect's HP was restored by 2 points.") show as a modal card that any tap, A or B closes. Not built yet: drag to reorder, fusion, Mart, PC boxes, options.

### 5.5 Party (M7) — `party.png`

![party](touch_ui/party.png)

- **Bottom:** 2×3 cards of 152×56: icon, name, level, HP bar, status chip, held-item marker.
- **Top:** the focused Pokémon at 2× with name, HP, item.
- **Tap a card:** focus it (the top screen updates), then an action sheet slides up from the footer with that Pokémon's actions: Summary, Switch, Item, Fuse with…, Unfuse (fused only), field moves (Cut, Flash…) as upstream lists them. Tapping the focused card again opens the sheet too.
- **Drag a card onto another:** swap order. A ghost of the card follows the stylus and the target card highlights. Buttons: A → Switch → A on the target, as upstream.
- **Footer:** Back (B), Summary (A shortcut), Fuse (X, opens §5.6 with this Pokémon in the head slot).

### 5.6 Fusion (M7) — `fusion.png`

![fusion](touch_ui/fusion.png)

This is the screen that makes the dual screen feel intentional.

- **Bottom:** a HEAD slot (8, 30, 132, 96) and a BODY slot (180, 30, 132, 96), a ⇄ swap button between them (32×40), and the party as 6 icons of 48×56 underneath. Each slot says what it contributes (head: name prefix, first type, its stat share; body: second type, its stat share), taken from the M5 fusion code, not hard-coded text.
- **Drag a party icon into a slot** to fill it. Drag a slot's Pokémon out, or tap it, to empty it. ⇄ swaps head and body.
- **Top:** a live preview of the result: the fused sprite at 2×, its name, types, and each stat with its difference from the head. The preview updates the moment either slot changes, so flipping ⇄ shows both fusions back to back. Only the two sprites involved are loaded through the battler LRU (FEASIBILITY §4), so previews cost one cache slot.
- **Buttons:** A on a party icon fills the first empty slot (head first). D-pad up into a slot, A empties it. X = ⇄. START or Fuse! = confirm.
- **Fuse!** (216, 212, 100, 24, primary) is disabled until both slots are filled and the pair is legal (same rules as upstream: no fusing a fused Pokémon, eggs, etc.; the message for a refusal comes from upstream). Then upstream's own Yes/No and messages run, as an event would. Unfuse uses the party action sheet and upstream's flow.
- **Super Splicers** use the same screen with the level rules upstream applies.

### 5.7 Bag (M7) — `bag.png`

![bag](touch_ui/bag.png)

- **Bottom:** pocket tabs (6 × 53×28), a list of 296×32 rows (5 visible) with icon, name, quantity, a 10 px scrollbar on the right (drag it to jump).
- **Top:** the focused item's icon, name, quantity and full description. Upstream has to squeeze the description under the list; here it gets the whole top screen.
- **Scrolling:** drag the list (momentum, §7.2). Tap selects; tapping the selected row again = Use. L/R or swipe left/right changes pocket.
- **Footer:** Back, Use (A, primary), Give (X). Toss and Register live in the action sheet that a tap on the focused row also opens.
- **Using an item on a Pokémon** pushes the party grid in "choose a Pokémon" mode.

### 5.8 Save, Mart, PC-lite, text entry, options (M7)

- **Save:** a card with player name, badges, play time, party icons and the save slot's last time; Save (primary) and Cancel. The upstream "overwrite?" Yes/No follows as §5.2. Progress shows on the card; the top screen stays on the map.
- **Mart:** the bag list with prices; choosing an item opens a quantity panel: −/+ buttons (48×40), a drag slider, the total, Buy. Upstream messages on top.
- **PC-lite:** a 6×5 grid of 48×36 boxes per page (box name header, ◀ ▶ pages), party column on the left; drag between box and party, or A to pick up / A to drop, as upstream's PC.
- **Text entry** (`keyboard.png`): a QWERTY keyboard, keys 28×32 on a 30 px pitch, ⇧/abc, space, ⌫ (B), Default (Y), OK (START). Replaces the `pbEnterNPCName` stand-in (D-025). The max length shows in the header.
- **Options:** rows of 304×32 with ◀ value ▶ steppers (tap the arrows or the value to cycle). Includes the move effectiveness hint and text speed.

![keyboard](touch_ui/keyboard.png)

## 6. Transitions

All short and none of them block input (rule 4).

| What | Bottom | Top | Frames |
|---|---|---|---|
| Drill down (party → summary) | new screen slides up 24 px and fades in | inspector cross-fades | 8 |
| Back | reverse of drill down | reverse | 8 |
| Sibling tabs, next/previous Pokémon | content slides horizontally in the swipe direction; header/tabs stay | sprite swaps with a 4-frame fade | 8 |
| Action sheet | slides up from the footer, dims the content behind (tap outside = close) | — | 6 |
| Battle start | dock folds away while the top screen plays the battle transition, then the command panel rises | battle transition | match top |
| Battle end | command panel drops, dock returns | fade back to map | match top |
| Event starts | dock dims (no motion) | — | 4 |

Easing: ease-out cubic. A drag ghost follows the stylus 1:1, and snaps back over 6 frames when dropped on nothing.

## 7. The widget layer (`src/ui/`)

### 7.1 Shape: immediate mode with persistent focus

The renderer is citro2d drawing quads each frame (D-010) with no allocation inside the frame loop. An **immediate-mode** UI fits that best: each screen's `update()` calls `ui.button(...)`, `ui.list(...)` every frame; each call draws itself and returns what happened. There is no widget tree to build, keep in sync or free. The only state that persists across frames is small and fixed: the focused id, the pressed/captured id, scroll offsets and drag state, held in a fixed table inside `Ui`.

```cpp
namespace pif::ui {

struct Rect { int16_t x, y, w, h; bool contains(int px, int py) const; };
using Id = uint16_t;   // stable per screen: constants or base + index

enum class Act : uint8_t { None, Up, Down, Left, Right, Confirm, Cancel, PrevPage, NextPage, Alt /*X*/, Aux /*Y*/, Start };

// One frame of input, merged from buttons and touch (7.2). Built once per frame in main().
struct InputFrame {
  uint32_t down, held;      // raw keys, for scenes that want them
  Act act;                  // the semantic button action this frame (first one wins)
  Touch touch;              // gesture state, 7.2
};

class Ui {
 public:
  void begin(const InputFrame& in, Painter& p, TextCache& text);
  void end();                                   // resolves D-pad focus moves, draws overlays

  bool button(Id id, Rect r, const char* label, const Style& s = {});   // true = activated
  int  tabs(Id id, Rect r, const char* const* labels, int n, int current); // returns new current
  ListEvent list(Id id, Rect r, int count, int row_h, RowFn draw_row, void* ctx);
  bool drag_source(Id id, Rect r, uint32_t payload);                    // true while dragging
  bool drop_target(Id id, Rect r, uint32_t* payload_out);               // true on drop
  int  stepper(Id id, Rect r, int value, int lo, int hi);
  void sheet(Id id, const char* const* actions, int n);                 // action sheet (overlay)
  Swipe swipe(Rect r);                                                  // None/Left/Right/Up/Down

  Id focused() const;
  void focus(Id id);                            // screens set the initial focus on enter
};
}
```

Every widget call registers its rect and id in a per-frame array (`kMaxWidgets = 64`). Hit tests happen in the call itself against this frame's touch state. D-pad focus moves are resolved in `end()` using the rects registered this frame, and take effect on the next frame (one frame of latency, invisible at 60 fps).

### 7.2 Touch input: `TouchTracker`

Pure C++, no libctru types, so it is host-tested with recorded traces (D-009).

The New 3DS panel is resistive and single-point: two fingers report their midpoint, the first sample after landing is often off by several pixels, and readings jitter by about ±2 px. `main()` reads `hidKeysHeld() & KEY_TOUCH` and `hidTouchRead()` each frame and feeds the tracker:

| Rule | Value |
|---|---|
| Landing | the first frame of a press is used for highlight only; the position used for hit testing is the second sample (16 ms later) |
| Smoothing | median of the last 3 samples while held |
| Tap | lifted within 8 px of the landing point (any duration) |
| Drag | starts once the point moves more than 6 px from landing; the widget under the landing point captures it |
| Swipe | at least 40 px in under 15 frames, dominant axis at least 2× the other, measured from landing to the last **raw** sample (the median lags two frames and missed short flicks; built in M5) |
| Lift | the last smoothed point before release (the release frame reads 0,0 and is ignored) |
| Momentum (lists) | release velocity = mean of the last 4 frames; decays ×0.92 per frame; stops below 0.5 px/frame or at the ends (no overscroll bounce) |

Arbitration: a captured touch (drag, press on a button) owns the UI until lift; D-pad actions that frame still move focus but do not activate anything. Buttons pressed on the same frame as a tap are handled first.

### 7.3 Drawing: `Painter` and `TextCache`

- `Painter` is a thin interface over citro2d: `rect`, `rect9` (9-slice from the windowskin atlas in `ui.pak`), `image` (a sub-rect of a texture), `text`. The 3DS build uses citro2d; host tests use a null painter that records calls, so layout can be asserted without a GPU.
- Depth: content 0.5, focus outline 0.6, sheet/overlay 0.8, drag ghost 0.9 (the overworld already uses 0.5 for bottom text and 0.85–0.9 for the message box on top).
- `TextCache` keeps parsed `C2D_Text` keyed by (string pointer, length, hash) in a fixed 128-entry table over one `C2D_TextBuf`, cleared when the bottom screen's screen changes. Today's code re-parses text when it changes (`Overworld::refresh_text`); the cache does that automatically per label. Later, when `ui.pak` brings the pre-rasterised bitmap font (FEASIBILITY §5), only `Painter::text` and `TextCache` change.
- Icons (party, items, types) come from atlases in `ui.pak` and `mons.pak`; the UI never loads a file itself, it asks for an already-resident texture.

### 7.4 Focus graph for buttons

No hand-written neighbour tables. On a D-pad press, `end()` picks the next focus among this frame's registered rects: candidates whose centre lies in the pressed direction (within a 45° cone), scored by distance along the axis plus twice the cross-axis offset. Lists and grids register a single id and handle their own internal cursor, wrapping like upstream menus. A screen may override one edge (`ui.link(from, dir, to)`) where geometry gives the wrong answer. Host tests assert the graph for every screen's layout (each target reachable, Back reachable).

### 7.5 Screens and the stack

```cpp
class Screen {
 public:
  virtual void enter(Ui& ui) {}
  virtual Result update(Ui& ui) = 0;          // draws the bottom screen through ui; returns Stay/Push/Pop
  virtual void draw_top(const TopContext& t) {} // the inspector, drawn after the scene
  virtual bool pauses_world() const { return true; }
};
```

- `BottomStack` holds up to 6 screens in fixed storage (no heap), plays the transitions in §6, and routes input only to the top one.
- `draw_top` lets the focused bottom screen draw its inspector over (or instead of) the scene: the summary sprite, the bag description, the fusion preview. The scene still draws first, so a screen can choose to dim the map or cover it.
- The overworld's current `draw_bottom` becomes the `OverworldDock` screen; `MessageBox` keeps the top-screen text and pushes a `ChoiceScreen` when `MessageState::choice_count > 0`, which calls `World::close_message(choice)` when answered.

### 7.6 Theme

One `Theme` struct of colour tokens (`bg`, `panel`, `panel_hi`, `edge`, `text`, `dim`, `accent`, `primary`, `danger`, `ok`, and 18 type colours) plus metrics (radius 4, focus width 2, header 24, footer 32). The current overworld constants (`kBottomBg`, `kAccent`) move into it. Later the 9-slice windowskin from the user's game can replace flat panels without touching screens.

### 7.7 Sound

Tap/confirm, cancel and buzzer (disabled action) use the same sound effects the game's own menus play for decision, cancel and buzzer, played once the audio module exists. Until then the hooks are no-ops.

### 7.8 Budget

Bottom screen: at most about 400 quads and 60 text objects per frame; target under 1.5 ms CPU in Azahar. Widget table 64 × 16 bytes, text cache 128 entries + one 4,096-glyph buffer, screen stack 6 × 4 KB. All reserved at start-up.

### 7.9 Files

| File | Contents | Host-tested |
|---|---|---|
| `src/ui/touch.h/.cpp` | `TouchTracker`, `Touch`, gestures, momentum | yes (traces) |
| `src/ui/input.h/.cpp` | `InputFrame`, key → `Act` mapping | yes |
| `src/ui/ui.h/.cpp` | `Ui` core: registration, hit tests, capture, focus graph | yes (null painter) |
| `src/ui/widgets.cpp` | button, tabs, list, stepper, sheet, drag/drop | yes |
| `src/ui/painter.h`, `painter_c2d.cpp` | `Painter` interface, citro2d backend | — |
| `src/ui/text_cache.h/.cpp` | `TextCache` | — |
| `src/ui/theme.h` | tokens | — |
| `src/ui/screen.h/.cpp` | `Screen`, `BottomStack`, transitions | yes |
| `src/app/screens/*.cpp` | one file per screen (summary, choice, battle_*, party, bag, fusion, …) | layout + focus graph |

## 8. Build order

Each step depends only on the ones above it.

1. **With M5 (summary):** `touch`, `input`, `ui` core with `button` and `tabs`, `Painter` (c2d + null), `TextCache`, `Theme`, `Screen`/`BottomStack`; the Summary screen; a debug way to open it (until the dock exists, the party strip from §5.1 can be the entry point, or a key in the test build).
2. **Right after M5, small:** `ChoiceScreen` and tap-to-continue (§5.2), moving choices off the top screen. Needs only step 1. *Built as `screens::ChoicePanel` (D-035); number input is left for M7 with the stepper.*
3. **M6:** `list`, `sheet`; battle command, moves, battle party and battle bag screens.
4. **M7:** `drag_source`/`drop_target`, `stepper`, momentum lists; overworld dock, party, bag, fusion, save, mart, PC-lite, keyboard, options.

### 8.1 Exit checks per step

- Every screen: host test of its focus graph; Azahar run driven by buttons only, then by touch only (Azahar maps the mouse to the touch screen).
- Touch tracker: traces for tap, slide-off cancel, drag, swipe, two-finger midpoint jump, noisy landing.
- Hardware (your checklist): thumb use of the dock, battle and fusion screens; stylus precision on the keyboard; the swipe thresholds.

## 9. Open questions (none block M5)

- **Effectiveness hint in battle:** default on for species already seen? It is not in upstream. Easy to flip; listed in Options.
- **Tap-to-walk on the minimap:** possible later (pathfinding exists from M3 tests), but it changes how the game plays, so it is out of scope unless you want it.
- **Left-handed layout:** the footer puts Back left and the primary action right. A mirror option is cheap if wanted.
