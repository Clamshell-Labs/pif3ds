# How to play

Installing is covered in the [README](../README.md). This page is the full list of screens and controls.

With packs installed the app starts on the **launch screen** (D-061): the logo over two random
fusions, "Touch the screen to start", then Continue (the last played save), New Game, Save slots,
Options and Credits. There are three save slots for separate playthroughs (`game.sav`,
`game2.sav`, `game3.sav` in `sdmc:/3ds/pif3ds/`; an older single save shows up as slot 1).
Save slots lists them, continues or starts any of them, and deletes one after asking. Credits
rolls the game's own credits (from your game files) and then this port's. New Game opens the
character screen (name and gender, D-073); names are typed on the on-screen keyboard (tap keys, or
D-pad + A; B deletes, START is OK). After Confirm comes the game mode (Classic, Remix, Expert or Randomized with its settings; Legendary once you have won the League in a save; D-124), the starters' region if you have another save, and the difficulty (Easy, Normal or Hard, D-121), and the player wakes up in the bedroom in pajamas, as the game's intro leaves you (D-051). Controls
while walking: D-pad walks (tap to turn), hold B to run, A talks to the event you face and
advances messages (B also advances; D-pad and A pick choices), and START opens the menu. Events run their real command
lists: Mom's intro and the wardrobe, the rival's nickname prompt (keyboard), Oak's walk to the
lab, the starter balls across the counter, trainers that spot you, Oak's Parcel, and Brock.

The bottom screen while walking is the **dock**: map, badges and clock; the party strip (tap a
Pokémon for its summary); the minimap; and **Pokémon**, **Bag** and **Save**. Tap them, or press
X to give the dock the D-pad (A opens, B returns to walking). Y opens the party directly.
- **Party:** tap a card (or A) for Summary / Switch / Nickname; Switch, then tap the card to swap with. **Take** appears
  while the Pokémon holds an item. **Change moves** brings back a move it once knew,
  free of charge and anywhere (D-117).
- **Bag:** pocket tabs (tap, L/R or swipe sideways), tap a row to select it and again to use it
  (or Use). Medicine opens the party to pick a Pokémon. **Give** hands an item to a Pokémon to hold;
  berries, Leftovers, Choice items and the rest work in battle. **Sort** orders the pocket, **Toss** throws some away. The bike, rods, Escape Rope and Honey close the Bag and act on the map. The top screen shows the description.
  **DNA Splicers** open the fusion screen: pick two Pokémon, tap one of the two fusions shown on
  the top screen, then the ability, nature and moveset; on a fused Pokémon they unfuse it (D-055).
  Each fusion or unfusion uses one up; **Infinite Splicers** never run out.
- **More items:** the **Poké Radar** (charged by walking) shakes patches of grass where rarer
  Pokémon wait. **DNA Reversers** swap a fusion's head and body. **Ability Capsules** change the
  ability, **Incubators** make an egg ready to hatch, **Sacred Ash** revives the whole party (D-103).
- **SELECT:** items that do something on the map have **Register** in the Bag. SELECT then opens a list of them, with the
  party's field moves such as Fly (D-128).
- **Company:** some characters walk behind you for a while. Press A at them to talk. With them you can't cycle, fly or
  dig (D-127).
- **Pokémon hats:** once you have unlocked them, **Hat** in the party and on the summary puts one of your own hats on a
  Pokémon. Move it with the D-pad or the pen, L mirrors it, R turns it over (D-129).
- **Fusion sprites:** **Choose its sprite**, under "Fuse them?", picks one of the fusion's drawings (D-101).
- **Fly, Teleport, Dig and Flash:** tap a Pokémon that knows one and its button appears. Fly and Teleport
  need a badge and open sky. They open the town map with the towns you have been to: the D-pad goes from one to the
  next, L/R through all of them, and A flies. By touch, tap a town and tap it again. The **Teleporter** in the Bag
  works the same way. Dig leads out of a cave (D-102).
- **Quests:** the button in the START menu, or the Quest Journal in the Bag, lists the side quests: who gave them, where, and
  what to do. The man who hands out quest rewards gives you the Quest Journal. A second tab has the completed ones (D-119).
- **Town map:** use the Town Map from the Bag, or press A at a map on a wall. Drag it or move the cursor; the top
  screen names the place.
- **Slot machines:** press Down for each coin (1 to 3), A to spin, then A to stop each reel. **Voltorb Flip:** A turns a
  tile over, X marks it instead, B quits. Both work by touch too.
- **Surf:** face the water and press A. **Strength:** press A at a boulder, then push it with A.
  **Fishing:** use a rod facing the water and press A at "Oh! A bite!".
- **Save:** the save card and Save; the file is written atomically with a backup (D-047).
- **Poké Mart:** Buy / Sell tabs, tap an item for the quantity panel (D-053). **PC:** face
  the Pokémon Center PC and press A for the boxes, your own item storage and the Wallpaper Lottery (with the Quest
  Journal), or use the **Box Link** from the Bag for the boxes (D-131). There are 40 boxes;
  L/R, the arrows or a swipe change box. Tap a Pokémon for its menu: move, summary, fuse or unfuse,
  nickname, store or withdraw, item, release. **Y** changes what a tap does: open the menu, pick up
  at once, or mark two corners of a group to move or release together. Tap the box's name (or **X**)
  to jump to a box, sort, select everything, rename the box or change its wallpaper (D-103). **Gym battles:** tap the Pokémon to use, then Confirm (D-056).
- **START menu (M9):** Pokédex, Pokémon, Bag, Map, Save, Options, Quit game and Close (Pokédex and Map once you have them); the top screen shows a
  trainer card with play time and how long ago you last saved. **Quit game** asks "Save before
  quitting?" (Save and quit / Quit without saving / Back) and shows the last save time (D-057).
- **Pokédex:** Seen and Owned tabs; D-pad or tap picks, L/R or a vertical swipe turns the page, X searches
  by name or number. A (or a second tap) opens the page with the entry and its author: L/R, Up/Down or a
  sideways swipe goes to the next one, **Sprites** (X) shows its other drawings, each with its own entries,
  and Y shows the next entry when there are more. A species' first catch opens its page too (D-104).
- **Options:** UI style (Fusion Lab, Johto Touch, Kanto Classic or Unova Sleek: the look of every menu
  and battle, applied live), Text speed (Normal / Fast / Instant), Music volume and Sound
  volume (0-100%, applied live), Default movement (B runs, or
  Running: B walks), Battle effects (off skips what moves look like, for faster battles) and Debug tools. Saved to `sdmc:/3ds/pif3ds/options.dat`, separate from the save.
  Debug tools turns on the header bar, fps line, L/R map jump, SELECT+B blocked-tile tint,
  SELECT+Y random Pokémon and SELECT+X boy/girl sprite.
- **Options while playing** has two more pages (tabs, or L/R), saved with your game (D-121). **Challenge:** Difficulty,
  Level caps (no EXP at the cap), Battle style (Switch asks "Will you switch your Pokémon?" before a trainer's next one; Set
  doesn't), No reviving, and No heals in battles or outside. **Autosave** (off at first): when healing at a Pokémon
  Center, after trainer battles, or every 100 to 2,000 steps.
- **Easy** gives the whole party EXP, and poison doesn't hurt while walking. **Hard** raises trainers' levels by a tenth and
  makes them play their best.
- **Summary:** Info / Memo / Stats / Moves / Fusion tabs; L/R, the arrows or a vertical swipe change
  Pokémon; B closes. The battler is shown at 2x on the top screen. **Sprite** appears when artists
  drew the Pokémon more than once: it shows every version, six to a page (L/R turns), with the
  artist's name on the top screen. Tap one to use it for this Pokémon from then on (D-101).

**Battles (M6):** walking in tall grass raises wild encounters and trainer events start their
battles. The top screen shows the battle; the bottom screen has the command panel (tap FIGHT,
Bag, Pokémon or Run; in wild battles Y throws the last ball used), the four moves (Y shows a
move's details, B goes back), the party, the balls in the Bag, Yes/No and the move to forget.
Messages close by themselves after a moment, or tap / A / B. A catch asks for a
nickname (Yes opens the keyboard); with a full party it then asks
"Your team is full!" (Add to your party / Store to PC). After a battle, Pokémon that levelled up
evolve (B stops it). Losing sends the player back to the last Pokémon Center (or home) with the
party healed. With Debug tools on, **SELECT+Y** adds a random Pokémon or fusion, 5 Poké Balls and
2 Potions, and **SELECT+X** switches between the boy and girl sprite. Walking off a map edge continues
seamlessly into the connected map.
