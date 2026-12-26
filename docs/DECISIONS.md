# DECISIONS

Each entry: decision, alternatives, why. Newest last.

## D-001 Native runtime, no embedded Ruby (Phase 0)
- **Decision:** rewrite the runtime in C++17; translate data and event scripts at export time.
- **Alternatives:** port mkxp-z + MRI 3.1; mruby with RGSS shims.
- **Why:** the game targets mkxp-z/Ruby 3.1 (not RGSS1/1.8 as first assumed) with 163 k lines of scripts bound to Bitmap/Viewport/File/HTTP; no 3DS port of mkxp exists; memory and CPU would be tight. The real Ruby dependency in content is ~1,850 inline event snippets in scope, which the exporter can parse with `Ripper` and lower to native ops. Evidence: FINDINGS §1, §6.

## D-002 Exporter in Ruby
- **Alternatives:** Python (+ third-party Marshal reader).
- **Why:** native `Marshal.load` for `.rxdata`/`.dat`, and `Ripper` gives a faithful parse of the inline Ruby in events. Prototype loader loads all 808 maps in < 1 s.

## D-003 Game packs live on the SD card, not in RomFS
- **Alternatives:** embed packs in the 3dsx/CIA RomFS.
- **Why:** keeps binaries asset-free (shareable, nothing redistributed), lets 3dslink push only code, and makes re-exporting data independent of rebuilding code. Path: `sdmc:/3ds/pif3ds/packs/`.

## D-004 CIA requests 124 MB, 804 MHz, L2; budget for 64 MB
- **Alternatives:** `SystemModeExt: 178MB` (Dev1); Legacy.
- **Why:** 124 MB ("Prod") is the standard New 3DS app mode; 178 MB leaves less for system services. The memory budget (FEASIBILITY §4) fits in 64 MB so 3dsx launches under other hosts also work. RSF keys verified in makerom v0.19.0 sources; CI asserts the resulting exheader flags (`tools/ci/check_cia.py`). The 3dsx enables speed-up at runtime with `osSetSpeedupEnable`.
- **Observed (Azahar 2127.1.1, New 3DS mode):** CIA → APPLICATION region 124 MB; 3dsx → 96 MB. Not yet observed on hardware.

## D-005 Screen policy: 2x downsample overworld art, 1:1 on screen
- **Alternatives:** keep 32 px tiles and crop (12.5×7.5 tiles visible); fractional scale.
- **Why:** upstream overworld art is 2x-upscaled pixel art (97–100 % of 2×2 blocks uniform), so halving is near-lossless and shows 25×15 tiles on the 400×240 top screen. Battlers stay 96×96 native. Dialogue on top, menus/choices on bottom.

## D-006 Species scope = Gen 1 + whatever in-scope content references
- **Decided 2026-12-19.** ≈168 base species (151 + 17 used by early encounters, starter options and trades), ≈28 k fusions. The list is exporter configuration so it can grow.

## D-007 Build system: one non-recursive Makefile + Docker wrapper
- **Alternatives:** devkitPro's recursive template Makefile; CMake with the devkitPro toolchain file.
- **Why:** the template's recursion assumes `build/` is the object dir, which would collide with `build/packs`. A flat Makefile keeps 3DS, CIA and host-test targets together and readable. CMake can come later if the module count makes it worthwhile.

## D-008 Toolchain tools built from tagged sources
- **Decision:** `makerom` (Project_CTR `makerom-v0.19.0`) and `bannertool` (`diasurgical/bannertool` `1.2.0`) are compiled inside the toolchain image.
- **Why:** neither ships with devkitPro; building from tags avoids depending on release-asset names and keeps versions pinned. The base `devkitpro/devkitarm` image is currently `latest`; pin by digest once M2 starts relying on portlibs (opusfile, lz4).

## D-009 Host test harness is in-repo and dependency-free
- **Alternatives:** Catch2 / doctest / GoogleTest.
- **Why:** builds with `-fno-exceptions -fno-rtti` like the runtime, no fetch step, ~60 lines. Revisit if we need fixtures or parameterised tests beyond what golden-vector tables give us.

## D-010 Tilemap drawn per tile each frame (no cached render targets yet)
- **Decision:** the M2 renderer emits one citro2d quad per visible non-empty tile per frame (≤ 26×16×3 ≈ 1,250 quads), from a single per-map atlas.
- **Alternatives:** render layers into cached render targets and redraw only when scrolling crosses a tile (the brief's plan).
- **Why:** measured in Azahar: GPU ≈ 3 %, CPU ≈ 11–17 % of a frame at 60 fps on the largest in-scope maps. A cache adds VRAM (≈1 MB) and complexity (animated autotiles invalidate it every 250 ms). Revisit if hardware numbers or M3 (characters, weather, tone) say otherwise.

## D-011 Passability kept raw in the pack, evaluated at runtime
- **Decision:** packs store each tile's RMXP passage/priority/terrain values; `MapData::player_passable` ports Essentials' `Game_Map#playerPassable?` (004_Game_Map.rb:271-296).
- **Why:** the result depends on runtime state (bridge, surfing, bicycle), so it cannot be baked.

## D-012 Exporter reads game-defined tables from the user's scripts with `Ripper`
- **Decision:** `AUTOTILE_PATTERNS` and terrain tag definitions are parsed out of the user's own `Data/Scripts` as literals (`tools/exporter/lib/pif/ruby_literal.rb`), never executed and never copied into this repo.
- **Alternatives:** hand-copy the tables into C++/Ruby.
- **Why:** single source of truth, follows the user's game version, and keeps third-party data out of the repo. The literal reader refuses anything that is not plain data.

## D-013 Atlas format RGBA8 for now
- **Alternatives:** RGBA5551 (half the memory), ETC1A4.
- **Why:** tilesets carry 6–7 k distinct colours and soft alpha edges; RGBA8 avoids banding while texture memory is still far under budget (largest in-scope atlas 512×512 = 1 MB). Revisit with the full memory picture at M3/M4.

## D-014 Host tests double as a cross-language contract
- **Decision:** `make test` runs the Ruby exporter tests on a synthetic game folder (golden CRC), writes the resulting packs, and the C++ tests load them.
- **Why:** catches writer/reader drift without needing any real game data in CI.

## D-015 Movement in 1/240-tile units, at the game's 40 fps timing
- **Decision:** positions are kept in sub-units of 1/240 tile. Infinite Fusion runs Essentials at `Graphics.frame_rate = 40` (`001_MKXP_Compatibility.rb`), so walking is 10 frames and running 5 frames per tile there. At 60 fps that is 16 and 32 sub-units per frame (15 and 7.5 frames per tile); the distance left over when a step ends mid-frame carries into the next step, so running keeps the exact 125 ms per tile.
- **Why:** integer maths, no drift, and every Essentials speed (1–6) is a whole number of sub-units per frame. Without the carry, running would take 8 frames per tile (6 % slow).

## D-016 Neighbour maps stream in the background
- **Decision:** the world keeps up to 5 map slots of 3 MB each (current map plus its connections). Neighbours are read on a worker thread (New 3DS core 2 when available), which also checks the CRC; their textures are swizzled 64 rows per frame. Warps load the target synchronously while the screen is faded out.
- **Alternatives:** synchronous loads (measured 0.6 s stall in Azahar when crossing Pallet → Route 1, which pulls in Viridian's 2 MB pack); chunked reads on the main thread (SD reads would still eat most of a frame).
- **Why:** crossing an edge now costs at most one long frame (21 ms worst in Azahar). Until a neighbour is ready its edge behaves as closed, which only matters if the player reaches the far edge within a fraction of a second.
- **Revisit:** measure on hardware (checklist); if needed also move the swizzle to the worker.

## D-017 Default-state warps until the interpreter exists (superseded by D-021)
- **Decision:** the exporter walks each page's command list with all game state at its initial value and stores the first Transfer Player it reaches. M3 fires it for player-touch / event-touch triggers and fades 12 frames out and in. Everything else reports "needs the event interpreter (M4)".
- **Why:** lets M3 test doors and map transitions on real data; it is clearly separated (one flag and five fields) and goes away in M4.

## D-018 Player sprite baked from the default outfits
- **Superseded by D-099:** the player is drawn from the clothes they wear; the baked sheets remain for packs without `wear.pak`.
- **Decision:** the exporter composites Infinite Fusion's default boy (`red`, hair `3_red`) and girl (`leaf`) outfits into walk and run sheets in `data.pak`. No hue shifts (defaults are 0). X switches between them for testing.
- **Why:** outfit customisation is out of scope (FEASIBILITY); runtime layering would cost four textures per frame. The tall-grass fade is applied to the clothed sprite (Infinite Fusion swaps to an unclothed base sheet there, which looks like a bug we do not copy).

## D-019 RMXP priority layering ported per row
- **Decision:** priority-0 tiles draw first; every other (row, priority) group and every character is sorted by the z values Essentials uses (`TilemapRenderer#refresh_tile_z`: `row*32 + priority*32 + 32` on the screen's tile grid; `Game_Character#screen_z`: ground y, +31 for sprites taller than a tile). Equal z keeps creation order: tiles, then events, then the player.
- **Why:** the old two-pass draw (M2) put every high-priority tile over the player, which is wrong for tree tops and roofs north of the player.

## D-020 M3 starts in Pallet Town
- **Decision:** with packs installed the app starts outside the player's house in Pallet Town (map 42, 12,10). L/R jump to other exported maps for testing.
- **Why:** the real start (intro map 295) is driven by events and needs the M4 interpreter.

## D-021 Events run as exporter-compiled bytecode
- **Decision:** the exporter compiles every page's RMXP command list (and the Ruby inside Script commands and conditions, via Ripper) into a small stack bytecode (FORMATS, "Event bytecode"). Branches, loops, labels and choices become jumps. The runtime interpreter mirrors `Interpreter` in Essentials: one main interpreter for autorun and triggered events, up to 16 parallel ones, common-event calls 6 deep, a 10,000-step-per-frame runaway guard.
- **Alternatives:** interpreting the RMXP command list directly on the console (still needs Ruby for 1/5 of commands); embedding mruby (memory, startup cost, and the scripts call hundreds of Essentials methods we would still have to write).
- **Why:** keeps the runtime free of Ruby and Marshal; the exporter can report exactly what it could not translate (`event_coverage.json`).

## D-022 Script calls bind to natives by name
- **Decision:** a Ruby call the compiler recognises becomes `CALL native, argc`. The data pack lists the native names (NATV); the runtime maps them to its own enum (`natives.inc`) at load. Unknown names return nil and are reported once.
- **Why:** the exporter and runtime can add natives independently; ids can change between exports without breaking old builds silently.

## D-023 Ruby truthiness; untranslatable conditions are false
- **Decision:** only `false` is false (0 is true). A condition the exporter cannot translate compiles to `false`, and an untranslatable Script command is skipped and reported.
- **Why:** many scripted conditions guard optional content (outfits, late-game switches). Treating them as false is the "default game" path; treating them as int 0 (truthy) made Mom's intro loop forever.

## D-024 Script locals live in game variables 4064–4095
- **Decision:** local variables inside a Script command (`name = pbGet(1)`) are mapped to reserved game variables above the game's own range.
- **Why:** no separate frame storage in the VM; locals in these scripts are short-lived and never more than a handful per command.

## D-025 Stand-ins until later milestones
- **Decision:** battles return "won", `pbAddPokemon` only counts the party, `pbEnterNPCName` returns the default name, outfit and hat functions are untranslated (false). Each is a native, so M5–M7 replace them without touching the exporter.
- **Why:** lets the story events from Pallet onward run end to end now.

## D-026 The main interpreter copies its script
- **Decision:** the main interpreter copies the running blob into a 64 KB buffer when it starts. Parallel interpreters reference the map's blob and stop when the map unloads.
- **Why:** a cutscene that transfers the player keeps running after its map unloads, as in Essentials.

## D-027 Species scope and out-of-scope evolutions
- **Decision:** the exported species are Gen 1 (1–151) plus every species the exported maps reference: wild encounters, species symbols in event scripts (including both halves of `:B#H#` fusion symbols) and the parties of trainers the events battle. `--species 1-151,170` overrides it. Evolutions into species outside the scope are dropped and listed in the export report. The default today is 176 species.
- **Why:** the scope decision (2026-12-19). Dropping evolutions keeps every id the runtime sees resolvable.

## D-028 One deterministic sprite per fusion
- **Decision:** for head H and body B, use the custom sprite `H.B.png` if the credits list it as main; else the first main letter variant (`H.Ba.png`, …); else the first temp one; else the autogen sheet cell; else the head's base sprite. Upstream picks randomly among main variants each time.
- **Why:** reproducible packs and golden checks; the 3DS holds one sprite per pair. Alternate sprites can become a later option.

## D-029 Own zlib inflate
- **Decision:** `src/core/inflate.cpp` is a small puff-style decoder (stored, fixed and dynamic blocks, Adler-32) instead of linking zlib.
- **Why:** the toolchain image has no host zlib headers for the tests, and decoding is about 200 lines. It is host-tested against streams made by CPython's zlib.

## D-030 Fusion correctness by golden vectors from the game's own Ruby
- **Decision:** `make golden GAME=…` runs upstream `FusedSpecies.rb`, `SplitNames.rb` and the stat and move functions of `001_Pokemon.rb` (extracted verbatim, under stubs) for every head × body pair in scope, and diffs the output line by line against the C++ (`tools/golden/`).
- **Why:** the M5 exit criterion; reimplementing the rules from reading alone would drift on edge cases (Normal/Flying heads, duplicate types, name joins).

## D-031 Fusion symbols compile to ids
- **Decision:** the script compiler turns `:B16H74` into the int `16 * NB_POKEMON + 74`; species values in the VM are ints (species id) or symbol hashes.
- **Why:** gift and trainer scripts name fusions directly; ints avoid a fusion symbol table.

## D-032 Pokémon creation follows Pokemon.new; splicer fusion follows PokemonFusion.rb
- **Decision:** `create_pokemon` and `fuse` mirror upstream, including that the fusion screen offers each part's hidden ability slot (pbChooseAbility receives ability objects as its "hidden" flags, which are always truthy). The player's choices (moves, ability, nature) are arguments, so M7's fusion screen supplies them. Nicknames and the PC box are not in M5.
- **Why:** matches the game; the UI is a later milestone.

## D-033 Bottom-screen UI layer
- **Decision:** immediate-mode widgets (`src/ui`) over a `Painter` interface (citro2d on the 3DS, a recording painter in tests), with D-pad focus moves by a cone search over the frame's widgets. Swipes are measured on raw touch samples, taps on the smoothed second sample. Screens live on a `BottomStack`; while one is open the world is paused. Until the M7 dock exists, Y opens the party summary; SELECT+Y adds a random Pokémon (debug).
- **Why:** docs/TOUCH_UI.md §7. Swipes on smoothed samples lagged by two frames and missed short flicks.

## D-034 Battler texture cache
- **Decision:** 16 battler textures (128×128 RGBA8, 1 MB of linear memory), least recently used replaced, filled straight from the indexed sprite into the tiled layout.
- **Why:** a battle needs at most 2–4 battlers plus party icons; 16 covers the summary and battle with room to spare.

## D-035 Event prompts live on the bottom screen
- **Decision:** while a message is shown, the bottom screen is a `ChoicePanel` (`src/screens/choice.*`): one full-screen "tap to continue" button, or the event's choices as buttons (2 side by side, 3–4 rows, 5–8 in two columns). `MessageBox` keeps text layout and paging on the top screen, reports a `Prompt`, and applies the panel's result. A/B still page text in `MessageBox`; in a choice, the D-pad cursor wraps as upstream and B returns the cancel value. When `MessageBox` used a key in a frame, the panel gets that frame without it, so one press never does two things.
- **Why:** TOUCH_UI §5.2 / §8 step 2. The panel is not on the `BottomStack`, because the world (and the event) keeps running under a message.

## D-036 Essentials formatting tags are dropped from messages
- **Decision:** `<b>`, `<i>`, `<u>`, `<ac>`, `<c2=…>`, `<fs=…>` and similar tags are removed when a message is expanded; `<br>` becomes a line break. Text that only looks like a tag (`<3`) stays.
- **Why:** the intro's "Introducing: <b>DNA SPLICERS!</b>" showed the tags. Bold and alignment can come later if they matter.

## D-037 Battles are checked against the game's own engine
- **Decision:** `tools/golden/battle_golden.rb` loads the game's scripts headless and runs its real `PokeBattle_Battle` on random scenarios (wild and trainer, 1–3 Pokémon a side, fusions included). Moves follow a fixed policy (first usable move counting from turn + battler index; the foe targets the player directly), and a round limit of 100 ends a stall as a draw. Every random draw in the game (`Kernel.oldRand`, which upstream's `rand` wrappers all use) comes from a shared xorshift32 generator, and the C++ engine uses the same generator in the same order. `make battle-golden` replays each scenario in C++ and compares every message, HP change and ability splash; `RNGLOG=1` also logs every draw with its Ruby caller.
- **Why:** the brief asks for damage and catch rates that match golden vectors. Comparing whole battles also checks turn order, accuracy, crits, statuses, abilities and the order of messages, and a mismatch shows the first line that differs.
- **Excluded:** building a fusion's species data draws `rand(2)` three times for its wild held items, many times per battle. Those draws are not battle mechanics, so the oracle makes them deterministic. Metronome scenarios are skipped: it picks from upstream's whole move table, and data.pak holds only the 680 moves in scope.
- **The engine is a port, not a rewrite:** names follow upstream (`pbUseMove` is `Battler::use_move`) so the two can be read side by side. Upstream quirks that change what the player sees are kept, for example Camouflage (a trailing comma makes it Grass type in most places) and Bide's first-use message.

## D-038 No held items in battle (for now)
- **Replaced by D-074** for battles and D-075 for wild Pokémon and trainers.
- **Decision:** battlers never hold items in the M6 engine: item handlers, berries, Choice items, Pickup and Harvest do nothing. Wild Pokémon are generated without held items.
- **Why:** the brief's scope (Pallet to Pewter) gives no held items to the player, and trainers before Brock hold none. Leaving them out removes about a third of upstream's battle handlers. They can be added later if the scope grows.

## D-039 Moves run on a copy of the move
- **Decision:** a move from the battler's moveset runs on a copy, which is written back afterwards unless Mimic or Transform replaced the moveset meanwhile.
- **Why:** upstream swaps in new move objects while the old one finishes its turn. Running in place made a just-mimicked move take effect at once.

## D-040 Poké Balls are the only battle items; the Bag is behind an interface
- **Decision:** the battle's Bag command throws Poké Balls only (Potions and other battle items come with M7's bag). The 22 standard balls with Essentials handlers are ported; Lure Ball (needs the encounter type), Moon Ball (family evolutions), Dream Ball and the add-on balls of `052_AddOns/New Balls.rb` are not. The battle reaches the Bag and the Pokédex through `battle::Peer`; the overworld stores caught Pokémon after the battle (`Battle::caught_mons`), so nicknaming and the PC stay outside the engine. `Pokemon::ball` (the old reserved byte) holds the `$BallTypes` index.
- **Why:** the early route only sells and gives balls; the interface lets the golden test supply a Bag and the 3DS supply the real one.

## D-041 Wild encounters: classic mode, single battles
- **Decision:** `world::Encounters` ports `PokemonEncounters` and the steps of `pbBattleOnStepTaken` over the ENCT record: step chances with the accumulator, time-of-day tables, alternative grass, the lead Pokémon's abilities (Stench, Illuminate, Static, Intimidate, Hustle and the rest), and the 1-in-5 wild fusion. Classic encounter tables only (no modern or randomized modes), always single battles (a double-grass roll is not made), no Repel, flutes, held items or overworld weather yet. The world raises an encounter and the app takes it; until the battle screen (M6d) the app only shows it on the debug line.
- **Why:** the brief's scope (Pallet to Pewter) has no double grass, and the encounter rules are checked line for line against the game (`make encounter-golden`).

## D-042 Evolution after battle
- **Decision:** `mon::check_evolution_on_level_up` ports the level-up check, fusions included (both halves ready gives the player the game's head/body choice). Only the methods the species scope uses are ported (Level, LevelMale/Female, HasMove, Tyrogue's three); time-of-day and happiness methods never pass. Evolutions into species outside the scope are dropped at export, so those Pokémon do not evolve. `mon::evolve` changes the species, recalculates stats and resets the ability from the new species, as `Pokemon#species=` does. The evolution screen comes with M6d.
- **Why:** checked against the game in the battle golden test (333 evolutions in 2,000 battles).


## D-043 The battle AI is the game's own, checked against it
- **Decision:** `battle::TrainerAi` ports `PokeBattle_AI` for single battles: wild Pokémon pick a random usable move; trainers score each move (`pbGetMoveScore`: the function-code scores for every code the engine implements, rough damage, accuracy, immunities) at the trainer type's skill level, prefer standout moves at high skill, and switch out (`pbEnemyShouldWithdrawEx?`) or pick replacements (`pbChooseBestNewEnemy`) as upstream does. The skill comes from the trainer type (Lass 16, Worker 32, Gym Leader 100); the game's hard difficulty (every trainer at 100) is a later option. Trainers never use items: none in scope carry any (D-038). Upstream quirks are kept, for example: the factor of 8 (not 1) for a single-typed switch-in that makes any matchup it does not resist look super effective, `2/3` (integer 0) that zeroes the damage score of charging moves, and the damage-ability blacklists that compare a move's id with ability ids and so never match. `battle_golden.rb --ai` runs the game's AI for the foe (Lass, Rival and Gym Leader skill in turn) and `make battle-golden` replays it.
- **Why:** the AI's random draws interleave with the battle's, so only a line-for-line port keeps the golden test exact, and it makes the trainers behave as they do in the game.

## D-044 Trainer parties come from the game's trainer data (TRNR)
- **Decision:** the exporter writes the trainers that the exported maps battle (`pbTrainerBattle` calls in their events) to a TRNR record, and `mon::build_trainer_party` builds a party as `GameData::Trainer#to_trainer` does in classic mode at normal difficulty: listed moves or the level-up moves, listed ability index or the personal id's, gender from the trainer type, nature `(species id + type id) % 25`, IVs level/2 and EVs level×3/2. The placeholder species are game variables (MEW = the rival's starter in variable 250; DIALGA/PALKIA/GIRATINA = variables 1 to 3). Randomizers, rematches, modern/expert trainer lists and hard-mode level boosts are out of scope. `make trainer-golden` compares all 21 exported trainers with the game's `pbLoadTrainer`, then plays the Brock fight with plausible teams.
- **Why:** M6's exit criterion is a winnable Brock fight against his real fusion party.

## D-045 Battles run as a coroutine on their own thread
- **Decision:** `battle::BattleSession` runs `Battle::start()` on a second thread (`platform::Coroutine`: a libctru thread and two LightEvents on the 3DS, `std::thread` in host tests) with a strict hand-off: the UI thread resumes the engine and blocks until the engine asks for something (a message, a menu, an animation), then the engine blocks until the screen answers. Only one side runs at a time, so neither needs locks and the battle screen reads `Battle` directly. The evolution scene uses the same pattern. Stack 128 KB for the battle, 32 KB for evolution.
- **Why:** the engine is a line-for-line port of upstream, which calls the scene and waits for answers deep inside its phases (`pbCommandMenu`, `pbForgetMove`, `pbDisplayConfirm`). Turning that into a state machine would mean rewriting the engine and losing the golden-test correspondence; a coroutine keeps the code identical to what the golden test checks. Both threads sit on the app core, so it costs nothing while parked.

## D-046 What the battle hookup leaves out for now
- **Update:** double and triple battles, pairs of trainers and partners are real since D-114.
- **Decision:** double battles are fought as single battles (`pbDoubleWildBattle` fights the first Pokémon only: the Viridian Forest Beedrill pair; `pbTrainerBattle`'s double flag and the two-trainer pairing are ignored; `pbDoubleTrainerBattle` is skipped and counted as won, and no in-scope map uses it). IF asks for no nickname after a catch (see FINDINGS §14); its "Your team is full!" menu came in M7 (D-049). Battle messages all wait for input or close after 1.5 s (upstream closes plain messages after 1 s, shows "paused" ones for 3 s and lets "brief" ones linger while the next animation plays). No battle backgrounds or trainer sprites yet: a plain sky and ground.
- **Why:** the engine is single-battle only (D-037), and the rest needs screens from M7. Each item is listed so it can be done when its piece arrives.

## D-047 Save file: one slot, tagged sections, CRC-32, atomic replace
- **Decision:** `sdmc:/3ds/pif3ds/game.sav` holds one game (upstream has one slot too). A 16-byte header ("PIFS", u16 version, u32 payload size, u32 CRC-32 of the payload) is followed by tagged sections (fourcc + size), so a later version can add sections and skip ones it does not know. Tables are stored sparsely: set switches as a bitset, only non-zero variables, only used self-switch and event-time slots, the Pokédex as lists of set ids, the PC as (slot, Pokémon) pairs. A typical save is about 1 KB. Writing goes to `game.sav.tmp`, flushed; the old save becomes `game.sav.bak`; then the temporary file is renamed (the SD card's rename refuses to replace a file, hence the remove step). Loading tries `game.sav`, `.tmp`, `.bak` in that order and takes the first whose CRC checks out; a damaged save never changes the game state. Encoding and decoding are host code (`world/save.cpp`), the file steps are plain stdio (`platform/file.cpp`), both host-tested.
- **Why:** a crash or power loss at any point leaves a complete file in one of the three names. Upstream's Marshal save can't be read on the 3DS (no Ruby), and the port's state is its own anyway; nothing in the save is copied from the game's files.

## D-048 Menus: a dock instead of a pause menu, screens on a stack
- **Decision:** while walking the bottom screen is the dock (docs/TOUCH_UI.md 5.1): map, badges and clock, the party strip, the minimap, and Pokémon / Bag / Save. X gives the dock the D-pad (the player stops), B gives it back; Y opens the party directly. Screens push the next screen (party → summary, bag → party in "choose" mode) through `ui::Result::Push`, and the stack gives the focus back to the screen underneath when the top one pops. Start-up shows Continue (the save card) or New Game; New Game asks the player's name on the keyboard and starts where the intro would end (D-051), because the intro map (character creation, starter randomizer setup) isn't exported yet. Not built yet: dragging cards to reorder (Switch in the action sheet does it), the fusion screen, held items, Toss/Give/Register, Mart, PC boxes, options.
- **Why:** the dock is the dual-screen design this port is built around, and it needs no pause key. The rest follows the build order in TOUCH_UI §8; each missing piece is named so it can be picked up with the feature that needs it (the PC with Bill's PC, the Mart with Viridian's shop in M8).

## D-049 Items used from the Bag, and the team-full menu
- **Decision:** the Bag's Use works for HP and status medicine (Potions, drinks, status heals, Full Heal and the foods that copy it, Full Restore, Revive, Max Revive, Oran and Sitrus berries), ported from `ItemHandlers::UseOnPokemon` with upstream's messages and "It won't have any effect." rule; other items say "Can't use that here." for now. `ITMD` adds item descriptions, prices and use flags to `data.pak`. After a catch with a full party, IF's `promptCaughtPokemonAction` menu appears in battle ("Your team is full!": Add to your party picks the member that goes to the PC, cancelling asks again; Store to PC or B stores the catch), and a party with room takes the catch silently as IF does.
- **Why:** these are the items the Pallet–Pewter stretch hands out (Potions from Oak's aide and the Mart, Antidotes, Parlyz Heals); field items (Repel, Escape Rope, TMs, Rare Candy) need their features first.

## D-050 Optional plug-and-play CIA with the packs in RomFS
- **Decision:** `make cia-bundled` builds `build/3ds/pif3ds-bundled.cia`, which embeds the exported packs (`PACKS=build/packs` by default) under `romfs:/packs`. The app mounts the RomFS at start-up when there is one; packs on the SD card (`sdmc:/3ds/pif3ds/packs`) still win, and the RomFS is used only when the SD card has no `map_*.pak`. The plain `make cia` keeps an empty RomFS (D-003 still holds for the default build).
- **Why:** a test build is easiest to install as one file, for example over FTP. The bundled CIA contains game data, so it is for personal installs only: it is never committed, attached to a release or put on a public host (decided 2026-12-19).

## D-051 New Game wakes up where the intro ends
- **Decision:** New Game still skips the intro maps (name on the keyboard, boy by default; SELECT+X switches the sprite), but now leaves the player where the intro does: in the bedroom common event 101 would pick (map 69 for a boy aged 10, 68 for a girl), facing up, wearing the starting pajamas, with running shoes, and with the variables the intro sets (99 age = 10, 52 gender). The outfit system is reduced to the three clothes the opening uses (`OUTF` save section): `setupStartingOutfit`, `isWearingClothes`, `isWearingHairstyle`, `hasClothes?`, `obtainClothes` (no "put it on now?" question) and the bedroom wardrobe's `changeOutfit`, which takes the player out of the pajamas and then through the other owned clothes instead of opening the outfit picker. The overworld sprite doesn't change with the clothes yet.
- **Why:** the first hardware run found the bedroom stairs dead (variable 99 was 0, so the stairs sent the player to an unexported map) and Mom's "go get dressed" scene can't be passed without the wardrobe. Starting where the game starts keeps every opening event working as written.

## D-052 Trainers that spot the player, and counters
- **Decision:** the exporter stores the number in an event's name (`Trainer(n)`, `Counter(n)`) in the event record's former reserved byte (FORMATS `EVNT`). The world ports `pbCheckEventTriggerFromDistance` (after each player step, and after an event finishes a step), `pbCheckEventTriggerAfterTurning` (a trainer that turns to face the player), `pbEventCanReachPlayer?` and `pbEventFacesPlayer?`. The action button reaches across counter tiles (passage bit 0x80) as `check_event_trigger_there` does. Touch triggers also fire after steps of a forced move route, as upstream's `update_event_triggering` does; only wild encounters wait for the route to end.
- **Why:** without these the rival never challenged the player in Oak's lab (so Oak's "Don't go out!" scene repeated), route trainers only fought when talked to, and Oak's starter balls, the Mart clerk and the nurse sit behind counters.

## D-053 The Poké Mart as one touch screen
- **Decision:** `pbPokemonMart` opens a bottom-screen shop with Buy and Sell tabs instead of upstream's "Buy / Sell / Quit" message loop. The greeting, the money, the focused item and its description sit on the top screen. Picking an item opens a quantity panel (upstream's number chooser: Up/Down ±1 wrapping, Left/Right ±10, plus - and + buttons) with the running total. Its Buy or Sell button stands in for upstream's "That will be $N. OK?" question. Quit (B) closes the shop with upstream's "Please come again!". The rules follow `PokemonMartScreen`, ported to `world/mart`: important items (key items, TMs, HMs) are bought one at a time and leave the stock once owned; 10+ Poké Balls add a Premier Ball; selling pays half the price; important items can't be sold. The exporter passes a stock array as one `"ITEM,ITEM"` string. IF's shared Mart interior (map 357) works through `enter_pokemart` / `exit_pokemart`, with Pewter's door as the only one in scope. The hat and clothes counters there aren't built.
- **Why:** with Buy and Sell on screen together, the player can switch between them without going back through the message. A separate confirmation after the quantity panel would add a tap without adding information.

## D-054 Bill's PC: one box screen, Move only
- **Decision:** `pbPokeCenterPC` says "\PN booted up the PC." and opens the Pokémon storage directly, skipping the "Which PC should be accessed?" list. A 6 × 5 box grid sits beside a party column. A tap or A picks a Pokémon up, and a second one puts it down; an occupied spot swaps. This is upstream's Move mode, which also covers Withdraw and Deposit. L/R or the arrows change box (8 boxes of 30, D-047), and B puts a held Pokémon back or leaves. Upstream's rules are kept (`world/storage`, from `pbHold` / `pbPlace` / `pbSwap`): the party's last able Pokémon can't be picked up or swapped for a fainted one, and the party closes up. The grid shows names and levels instead of icons; the focused Pokémon's battler is drawn large on the top screen. Not built: Release, Summary from the box, box names and wallpapers, item storage (`pbTrainerPC` in the bedroom still only reports itself).
- **Why:** 36 battlers would thrash the 16-slot sprite cache, and text cells keep the grid readable at 40 × 30 px. Move alone covers withdrawing and depositing, so separate modes would only add a menu.

## D-055 The DNA Splicers screen
- **Decision:** Use on DNA Splicers (or Super Splicers) in the Bag opens one fusion screen, run as a coroutine like the evolution scene (D-045). It asks "Use on which Pokémon?" and, for an unfused Pokémon, "Fuse with which Pokémon?" on its own party grid. Upstream's refusals come next: itself, an already fused partner, a fainted one. The two possible fusions are shown side by side on the top screen, standing in for `FusionPreviewScreen`, and the player taps one. Then come "Fuse X and Y?", a short merge animation with upstream's messages, the Pokédex entry, the ability and the nature (`FusionSelectOptionsScene`'s two rows, asked one after the other), and "What to do with the moveset?". Combine learns the head's moves through `pbLearnMove`'s forget-a-move prompts. The head leaves the party and variable 126 (`VAR_FUSE_COUNTER`) goes up by one. On a fused Pokémon it runs `pbUnfuse`. Each half gets back the EXP it had when fused plus what the fusion has gained since: the battle adds every gain to both halves, once per level step as upstream does. With a full party the player keeps one half and the other goes to the PC. The fusion's nickname choice, held items going back to the Bag, per-half shininess and the original ability index aren't kept. The body half recomputes its ability from its ability slot, and a shiny fusion's shine stays with the body.
- **Why:** with one screen there are no hand-offs between the Bag, the party menu and a separate preview scene. The choices upstream crams into one options screen become one tap each, so they fit the touch screen. The left-out details need data that this port's Pokémon record doesn't carry, and none of them come up between Pallet and Pewter.

## D-056 Gym team choice and the gym type scripts
- **Decision:** `PokemonSelection.choose(min, max, canCancel)` opens a bottom-screen picker. Party cards toggle when tapped and show their order. Fainted Pokémon can't be picked, because upstream's `rules()` drops the acceptFainted flag. Confirm works between min and max picks, and B cancels when the script allows it. The chosen members become the party for the battle. `PokemonSelection.restore` puts them back in the slots they came from, with whatever they gained. The saved party lives in `GameState` but isn't written to the save, because the dock (and so saving) is closed while an event runs. The gym scripts that look up `GYM_TYPES_ARRAY[pbGet(152)]` for "\V[5]-type" are rewritten by the exporter to one `setGymTypeName(5, 152, GYM_TYPES_CLASSIC)` call (`ScriptCompiler::REWRITES`), and the type table is read from the user's game scripts as a constant. Modern mode and randomized gym types aren't supported. `obtainHat` has no effect.
- **Why:** before this, Brock's "Do you want to challenge me?" condition was an untranslated script. Untranslated conditions are false, so Brock always said "Come back when you are ready", and his intro read "I believe in  hard defense". A rewrite table keeps the compiler small: these scripts use local arrays and indexing that nothing else in scope needs.

## D-057 START menu, UI styles and Options
- **Decision:** START opens a bottom-screen menu of six tiles (Pokémon, Bag, Save, Options, Quit game, Close) with a trainer card on the top screen, instead of quitting the app. Quit game asks "Save before quitting?" with the time since the last save ("3 min 12 s ago"), counted in play time from the last save or Continue. Save and quit only exits when the save was written. Options holds four of `$PokemonSystem`'s settings that matter in scope: UI style, Text speed (Normal 1, Fast 3, Instant: characters revealed per frame), Default movement (`runstyle`) and Debug tools, which gates the old testing keys and the header and fps lines. They live in `options.dat` (12 bytes, "PIFO" v1), not in `game.sav`, so they apply on the title screen and to every save. The five UI styles are colour and border schemes drawn by code (`ui::make_style`), each modelled loosely on a classic menu: Infinite Fusion's dark navy and gold, FireRed/LeafGreen's white panels with red accents and a border, HeartGold/SoulSilver's teal and gold, Emerald's pale green frames and Platinum's charcoal and orange. Battle Style (Switch/Set), sound volumes, frame skins and the text box frame aren't built.
- **Why:** players press START out of habit, and it used to exit to the Home Menu and lose unsaved progress. Code-drawn styles need no game graphics in the repository or the packs and cost nothing to switch at runtime. Keeping options out of the save avoids a save format change. Battle Style needs a switch prompt that the battle engine doesn't have yet, and volumes wait for audio.

## D-058 Audio
- **Decision:** the exporter writes `audio.pak` with every sound the exported scope plays: each map's autoplay BGM, the sounds named by Play BGM/ME/SE commands, `pbBGMPlay`/`pbMEPlay`/`pbSEPlay` calls and `\me[...]`/`\se[...]` message codes, the battle themes (`$PokemonGlobal.nextBattleBGM`, the trainer types' `battle_BGM`, the metadata defaults), the victory and capture jingles, the system SEs and the cries of the species in scope. The user's `ffmpeg` transcodes them to Ogg Vorbis (BGM/ME 32 kHz stereo, SE and cries 22.05 kHz mono), cached in `build/cache/audio`. On the console, `audio::Director` follows RPG Maker XP's `Game_System`: a map's music keeps playing into a map with the same track, an ME pauses the music and resumes it afterwards, the battle music replaces the map's until the battle ends, and the victory themes play as upstream does (wild: when the last foe faints, before EXP; trainer: before "You defeated"; leaders get the leader theme). `Backend3ds` streams the music and the ME through ndsp from a worker thread with Tremor (four 4096-frame buffers each) and decodes SEs whole into a 12-entry cache. Music and sound volume are new options (`options.dat` version 2). Buttons play the decision SE and D-pad focus moves play the cursor SE. A track the game folder lacks (the trainer type theme `gymleader`, `Lab`) is left out; a battle falls back to the default trainer theme, a map plays no music.
- **Why:** Vorbis gives about 1 MB per minute of stereo music, so the pack stays near the size of `mons.pak`. DSP-ADPCM would decode in hardware but would be about four times bigger. Tremor and libogg are already in devkitPro's portlibs. Streaming keeps memory use under 200 KB, whatever the track length. Pitch changes the playback rate, as RPG Maker does. Not built: BGS (ambient loops), the evolution music, cries outside battles other than `play_cry_from_species`, fading the music in, and per-map battle BGM overrides (no in-scope map has one).

## D-059 Doors
- **Decision:** an event page whose character name is set blocks the player even when the exporter can't find that graphic in the game folder (EVNT page flag 64), as RPG Maker XP does: it checks the name, not the image. A door event (named "door", or showing a `doors*` graphic) carries flag 32; while the player stands on, or steps off, a door event's tile, the runtime cuts the player sprite at the top edge of that tile, so the player walks into the doorway instead of being drawn over the building.
- **Why:** Infinite Fusion's shop and house doors show `Graphics/Characters/doors4`, which isn't in the game folder. The port treated those events as blank and passable, so the player walked onto the door tile and the door's own move route then stepped the player one more tile up, onto the roof (hardware report, 2026-12-20). The clip stands in for RMXP drawing the building's upper tiles over the player, which the per-row tile z (D-018) doesn't reproduce in the doorway.

- **Lamp posts (2026-12-26):** the "OutdoorLight" event on a lamp post has "door" in its name too, and it is active after dark, so the player lost everything above their feet under most lamps. The converter no longer marks it. The runtime also skips it in packs made before (`lamp_post`), so nobody has to convert again.

## D-060 Battler pixels and sprite credits
- **Decision:** Pokémon sprites are only drawn at 1x or 2x, at whole-pixel positions: battle 1x, summary/party/fusion/evolution/selection/PC 2x. Small slots (the dock, party cards) show a 1x crop around the top of the sprite's opaque area instead of a shrunken sprite. Send-out, recall and faint reveal or hide sprite rows at 1x instead of zooming. Each screen that shows a sprite large shows "Sprite by <artist>" from the game's Sprite Credits list (`MAUT` in mons.pak), as IF's Pokédex and fusion screens do.
- **Why (2026-12-20):** sprites should never look stretched, squashed or rescaled ("no mixels"). The 96 px sheet cells are the artists' 1x pixels, so only whole-number scales keep every art pixel square; the earlier 0.5x, 1.5x and 1.6x draws mixed pixel sizes. Also fixed: mirrored battlers were drawn 96 px to the right (citro2d mirrors a negative width in place).

## D-061 Launch screen, save slots and credits
- **Decision:** the app opens on a launch screen. The top screen shows a logo over two random Gen 1 fusions, revealed row by row at 1x (D-060) and changed every 6 s. The bottom screen says "Touch the screen to start", then offers Continue (a card for the last played slot), New Game, Save slots, Options and Credits, with IF's title track playing. There are three save slots: `game.sav` (the old single save's name, so an existing save becomes slot 1), `game2.sav` and `game3.sav`, each written atomically with its own backup (D-047). New Game takes the first empty slot; with all three used it opens the slot list, which also continues any slot, starts over in a damaged one after asking, and deletes a save after a confirmation showing its card. The last played slot is kept in `options.dat` (version 3). Credits rolls the game's own `Scene_Credits::CREDIT` text, exported from the user's game scripts with the top 100 sprite artists filled in as the game does, then this port's own credits (SteamGridDB art by ItzBadBones, Clamshell Labs' splicer model, the libraries, the Pokémon owners and a not-affiliated line), with the game's credits music. The bottom screen shows a custom fusion and "Sprite by <artist>"; the text auto-scrolls and can be paused, dragged or scrolled with the D-pad. The logo is the SteamGridDB Infinite Fusion logo by ItzBadBones, fetched by `make logo-src` like the HOME Menu banner's, or any PNG via `LOGO=`; the game's own logo is the fallback. The exporter trims it and area-averages it to fit 240 × 160 once, and the console draws it at 1x.
- **Why (2026-12-20):** the port needed separate playthroughs, a proper launch screen with that logo, and a credits section saying who all the existing work belongs to. Keeping slot 1 at `game.sav` means no migration step and no lost saves. The credits text and logo come from files the user supplies at export time, so the repository still holds no game assets. A smooth logo has no pixel grid of its own, so one careful resample on the PC and a 1x draw keeps every screen pixel uniform; scaling at runtime would not.

## D-062 Fusion Lab, the pixel UI style
- **Decision:** a new default UI style, "Fusion Lab", built from the approved mockups (design canvas, 2026-12-21) and a hand-corrected button. Its pieces are generated on the console by `ui::px` (`src/ui/pixel.cpp`), a C++ port of the mockup generator that reproduces it bit for bit (`tests/test_pixel.cpp` checks CRCs from `tools/skin/golden.py`, including `assets/ui/fusion_lab/back.png`): glossy capsules with a dithered gloss seam, cards with a teal outline and lip, selection rings cut from the `back_selected.png` corners, the DNA-pattern ground (a hand-drawn tile) and battler bases. The painter keeps each generated piece as a texture, keyed by kind, size and colour, in a 48-slot LRU cache, so a piece is generated once. Text uses the game's Power Green font at its native 13 px (and the 11 px cut for small text) from `ui.pak` (kind 5), with the DS drop shadow. Screens ask the theme through `ui::draw_ground`, `draw_card`, `draw_panel`, `draw_capsule`, `draw_footer`, `ground_text`, `draw_top_sheet` and `draw_top_title`, which fall back to flat rectangles for the older code-drawn styles, now numbered 1 to 5 (Night, Kanto, Johto, Hoenn, Sinnoh). Fusion Lab is the default unless the player picks another style: `options.dat` version 4 renumbers older files, so the old default (style 0) becomes Fusion Lab and a style picked by hand keeps its look. Buttons take an optional colour (START menu, launch, battle commands, Yes/No), and move tiles are capsules in the move's type colour. The Mart (mock a10), Bill's PC (a11), the DNA Splicers screen (a13) and evolution follow the same kit: list rows on one card with a coloured capsule for the selection, title bars and info cards on the top screen, the white message card. With Debug tools on, SELECT+L opens Bill's PC and SELECT+R a test Mart, so these screens can be checked without playing to them. The message box, the battle databoxes and the battle backdrop have Fusion Lab versions. B (Johto Touch), C (Kanto Classic) and D (Unova Sleek) are follow-ups.
- **Why (2026-12-20):** the code-drawn styles still felt like a dev version, and the goal is a hand-made pixel look on one uniform 1x grid ("no mixels"). Generating at runtime keeps all art in the repository original (only the font comes from the user's game, at export time, like every other game asset) and makes any button size possible without a sprite sheet per size. Caching makes the cost a one-off: the first frame that shows a new piece takes a few milliseconds.

## D-063 CIA only; on-device conversion planned

Decided 2026-12-20: the public release is the CIA only, no `.3dsx`. The release build may fetch the
SteamGridDB logo and icon. Plan for shipping without game files and converting on the console:
`docs/ON_DEVICE_CONVERTER.md`, `docs/SELF_UPDATE.md`.

## D-064 Reference game is IF 6.9.5 (upstream `releases` branch)

C0 of `docs/ON_DEVICE_CONVERTER.md`. Upstream `main` stopped at 6.4.5; players have 6.9.5, the
`releases` branch (checked at 503caa8, 2026-12-13). What changed, and what the port now does:

- Compiled GameData files are XORed with a 16-byte key from the game's own
  `Data/Scripts/001_Technical/000_Encryption.rb`. `RMXP.load` reads the key from the player's copy
  and decodes, as the game does; plain Marshal still loads (6.4).
- `NB_POKEMON` = 576 (fusion ids, `kDexIds`). Trainer parties may name fusions `"HEAD/BODY"`.
- `Sprite_Credits.csv` replaces `Sprite Credits.csv`; `GAME_VERSION_NUMBER` replaces `GAME_VERSION`.
- Mechanics: soft level cap (60% EXP at or over `LEVEL_CAPS_KANTO[badges]`, new `LCAP` record);
  fusions take the body's gender ratio unless a part is genderless; "extremely effective" and
  "mostly ineffective" messages for 4x and 0.25x; Camouflage on grass is Grass, otherwise Normal;
  species weight is no longer divided by 10 (Low Kick); last-ball critical captures are a flat
  x*6/12 and always succeed; AI medium/high skill thresholds 16/32. Not ported: hard mode's 1.1x cap,
  the level-caps challenge option, `caughtOffGuard` (surprise battles), sprite choice for starters.
- Fused names capitalize the suffix after a prefix ending in a space ("Mr. Saur").
- The Mart interior's character atlas needs 1024 px width.
- Scripts: Oak's lab starter balls (`show_starter`, `pbAddPokemonID` + `pif_sprite`, `.species`) and
  the Viridian Forest mushrooms (`$game_player.x == $game_map.events[@event_id].x …` =
  `onEvent?`) are rewritten; quest dialog icons and the name easter egg do nothing.

All four golden checks match 6.9.5: fusion (31,152 lines), encounters (216 walks), battles and AI
(289 + 289, 11 skipped as before), trainers (21/21). The goldens accept 6.4 and 6.9 layouts.

## D-065 Converter writes sprites, audio and fonts; audio stays in the game's formats

C3 of `docs/ON_DEVICE_CONVERTER.md`. `make export` now runs the C++ converter
(`pif_convert data --all`); `make export-ruby` keeps the frozen Ruby exporter as the reference.

- mons.pak: byte-identical to the Ruby exporter (31,152 sprites on 6.9.5). zlib (level 9) does the
  compression on both sides, so the converter links zlib (host `-lz`, 3DS portlibs `-lz`); PNG
  decoding uses zlib's inflate too (about 20% faster than ours).
- audio.pak: no transcoding. The game's own Ogg/MP3/WAV files are copied and the runtime decodes
  all three (Tremor, vendored minimp3 CC0, own WAV/MS-ADPCM reader). AIDX byte 13 says which.
  76 MB instead of 29 MB on the SD card; no ffmpeg anywhere, which the 3DS couldn't run anyway.
  `pif_convert audio-check` decodes every MP3/WAV in a pack; all 59 in scope decode, and PCM, ADPCM
  match ffmpeg sample for sample (MP3 has one extra silent frame at the start).
  Hardware to check: MP3 CPU cost on the audio thread, and 65,456 Hz Vorbis MEs through NDSP.
- The Ruby exporter's audio folder index is now sorted, so "x.mp3" vs "x.ogg" picks the same file
  on every machine (three BGM names in 6.9.5 have both).
- ui.pak: own TrueType reader and rasteriser; see FORMATS.md for the 38 glyphs where it differs from
  the Pillow tool (it matches FreeType).

## D-066 Self-update from GitHub releases (C5)

- A release is a tag `vMAJOR.MINOR.MICRO`: `.github/workflows/release.yml` builds the CIA with
  `APP_VERSION` from the tag and attaches `pif3ds.cia`, `update.json`, `SHA256SUMS.txt` and a QR
  code. Our code only: no packs, ever.
- The app (installed CIA only; not a `.3dsx`, not the development build with packs in RomFS)
  fetches `releases/latest/download/update.json` on a worker thread at start-up (no GitHub API,
  so no token and no hourly limit; 3 tries, 10 s apart). Newer = higher MAJOR.MINOR.MICRO than the
  compiled-in `kAppVersion`. The title screen then shows "Version x is out: tap to update".
- Update: the game's memory is freed, the CIA downloads to `sdmc:/3ds/pif3ds/update/`, its size and
  SHA-256 must match update.json and its title ID must be ours, then AM installs it over the running
  title (AM keeps the old one until FinishCiaInstall) and the app restarts into it.
- HTTPS is libcurl + mbedTLS from portlibs with the toolchain image's Mozilla CA bundle linked in
  (`pif_cacert`, ~216 KB), not the system's httpc TLS. The CIA grew by ~650 KB.
- makerom v0.19 ignores `-ver`/`-major` for a CIA built straight from an ELF, so the CIA's title
  version stays 0.0.0. Nothing depends on it; the HOME Menu just doesn't show a version.
- Not built yet: Options → "Check for updates" on demand. Needs a hardware test: TLS to GitHub and
  the install + restart, which Azahar can't show (its network runs without the sandbox proxy).

## D-067 Every map is converted; the story list decides the rest

`make export` and the 3DS setup now write a pack for every map in `MapInfos.rxdata` (743 in 6.9.5),
so no door leads to a map that isn't there. What costs space per species or per sound (battle
sprites, trainers, music) still follows a list of maps, `kStoryMaps` in `src/convert/job.cpp`: the
part of the story the port covers. Wild encounters are written for every map, minus species that
have no sprites yet.

- 742 of 743 convert. Map 97 is an unused copy of Route 1 without a tileset. A map outside the
  story list that can't be converted is skipped and logged; one inside it is an error.
- Packs are compressed (FORMATS.md "Compressed packs") and character sheets lose their clear
  borders: 742 maps take 17 MB, where 37 took 35 MB. The PC converts them in 8 s, about as long as the 37 took
  before, because maps that share a tileset are done together and its sheet is decoded once.
- Map slots are 4 MB (Goldenrod City, 237, needs 3.4 MB while it unpacks) and there are 7, since
  Kindle Road (559) touches six maps. That is 28 MB of the 3DS's memory, up from 15.
- `make map-check` reads all packs like the console and walks into every door, stair and warp that
  works in a new game, with the real `World`. 2,296 tried; 2,259 lead where the event says. The other
  37 are closed by the story (locked doors, tickets, lifts, scenes that start first). 16 maps that
  events refer to don't exist in the game's files either; those transfers leave the player in place.
- Edges reported as "do not touch" are maps the game shows side by side without a crossing.

## D-068 Pewter to Cerulean and Bill

The story list now runs from Pewter through Route 3, Mt. Moon, Route 4, Cerulean, its gym and
Routes 24 and 25 to Bill: 69 maps, 193 species.

- **Rewrites in one file.** Event scripts the compiler can't follow (objects kept in variables, arrays,
  blocks) are rewritten to calls it can. The list is `src/convert/rewrites.inc`: the C++ compiler
  includes it and the Ruby one parses it, so the two can't drift apart.
- **Pokémon pickers.** The `proc { |poke| ... }` a script passes to `pbChoosePokemon` becomes a short
  filter string (type, level, species, move, fully evolved) that `World::mon_matches` checks. Blocks
  that test anything else stay untranslated and show up in the coverage list.
- **Script constants** are found with any spacing around `=`. Before, `VAR_KARMA=222` was missed and
  the scripts using it were dropped.
- **Outfits** are symbol hashes, clothes and hats (`OUT2` in the save), not three fixed clothes. The
  Rocket uniform works from the Bag. The overworld sprite still doesn't change.
- **Moves.** 18 more effects: Autotomize, Haze, Worry Seed, Endeavor, Hex, Stored Power, Punishment,
  Nature Power, Dream Eater, U-turn, Fling (always fails: no held items), Head Smash, Flare Blitz,
  Sunny Day, Sandstorm, Hail, Spikes and Pay Day, with their trainer AI scores. `battle_golden.rb
  --moves A,B` gives every Pokémon one of the listed moves, so a new effect is tested on purpose. That
  found two older bugs: Conversion 2 only knew 8 resisting types, and a Pokémon switched in by U-turn
  lost a PP if it had U-turn in the same slot.
- **Not there yet:** the quest log and its rewards, the type expert battles, clothes, hat and hair
  shops (so the Rocket mission that needs the Cerulean disguise can't be finished), TMs and evolution
  stones from the Bag, the trade animation, and double battles (fought as singles).

## D-069 Route 5 to Vermilion, the S.S. Anne and Lt. Surge

34 more story maps (103 in all, 209 species). 1,741 of their 1,758 event scripts are translated.

- **The waiter job** on the S.S. Anne keeps arrays in game variables. Here the menu is one text
  ("a|b|c") and the dishes in the player's hands are a text of digits, with natives to add, swap and
  drop one. Text variables grew from 47 to 127 characters for this (`TEXT` in the save).
- **Day Care:** leave, collect, pay, 1 EXP a step and new moves work (`CARE` in the save). Eggs don't
  exist yet, so the Day-Care Man always says the two don't get along.
- **Trainer pairs** (`pbDoubleTrainerBattle`) used to count as won. They are now fought one after the
  other. A partner who joins the player (Blue or Lance at Saffron's gate) doesn't fight.
- **Rocket mission in the underground path:** the two grunts don't follow the player yet. The player
  blocks the deliveryman alone and the grunts appear for the scene after it.
- **Magikarp contest:** weights are whole numbers.
- **Lt. Surge's gym:** the locks work as in the game; the "!" bubbles over the next trash cans are
  left out.
- **Moves:** 27 more effects with AI scores, among them the double stat boosts, one-hit KO moves,
  Counter, Mirror Coat, Earthquake and Hyper Beam. Every move that a story trainer knows works now.
- **Not there yet:** eggs, the Fan Club's daily Pokémon, the hair salon, Lunar Feather hints, and
  traded Pokémon that disobey above the badge level.

## D-070: Vermilion to Lavender: quests, machines, dark caves

- **Story list:** 27 more maps (129 in all, 222 species): Route 11, Diglett's Cave, Routes 9 and 10,
  Rock Tunnel, Lavender Town, the first two floors of Pokémon Tower and Route 8.
- **Quests:** `questAccept`/`questFinish` keep the list in the save (`QUES`); names and texts come from
  `QUST`. The hotel questman hands out `QUEST_REWARDS`, the first being HM08 Flash. There is no quest
  log screen yet. Quests finished in older saves were not recorded, so they don't count.
- **TMs and HMs** are used from the Bag and are never used up. Who can learn what is in `LRNM`. Move
  tutors are `pbMoveTutorChoose` split in three calls, and only offer Pokémon that can learn the move.
- **Dark caves:** black but for a circle of 32 px around the player, 88 px after Flash (from the
  party screen) or the Lantern (from the Bag): half the game's 64 and 176, like everything on the map.
- **Event timer:** Control Timer runs in 60ths of a second and isn't saved.
- **Orphanage:** the Pokémon handed to Cerulean's officer is kept (`KEPT`) and given back in Lavender.
- **Left out:** the type experts, the Lunar Feather hint text, the second hat.

## D-071 Fusion Lab is the only UI style for now
- **Decision:** the five code-drawn styles (Night, Kanto, Johto, Hoenn, Sinnoh: flat coloured blocks from D-057) are removed, so Fusion Lab (D-062) is the only style. The UI style row stays in Options for Johto Touch, Kanto Classic and Unova Sleek, which will be built from their mockups later. `options.dat` is now version 5: a version 3 or 4 file (where any style other than 0 was a code-drawn one) is read as Fusion Lab, and a version 5 file keeps style numbers 0 to 3. The credits roll is drawn in light text with a dark shadow on the slate field, and IF 6.9.5's `<title>` heading tags are shown as headings instead of as text.
- **Why (2026-12-21):** the three new styles replace the earlier block styles, and the credits were dark text on a dark background.

## D-072: Bag items, Surf, Strength, the bike, held items

- **Bag:** evolution stones, Rare Candy, vitamins, Ether and PP items, herbs, Repel (and the Fusion
  Repel), the two flutes, Escape Rope and Honey follow `013_Items/002_Item_Effects.rb`. Items that act
  on the map close the Bag first (`World::use_field_item`). Stones and Rare Candy play in the evolution screen.
- **Held items** can be given from the Bag and taken in the party. In battle they work since
  D-074; on the map Everstone, Cleanse Tag, Pure Incense and Soothe Bell work.
- **Surf and Strength** need the game's 6 and 5 badges, or the Surfboard and the Lever. Unlike the
  game, Surf isn't offered where a rail or a rock covers the water: there the jump fails and leaves
  the player surfing on land.
- **Bike:** speed 5, and gone on entering a map without cycling. **Fishing:** press A at "Oh! A bite!";
  the player has no rod sprite.
- **Left out:** waterfalls, water currents and sliding on ice (all in D-095), Dive (D-082), Rock Smash's and Cut's field animations,
  the move animation before Surf, Exp. Candy, mail, and holding-item evolutions.
- `kConverterVersion` is 5: consoles convert again for the new sprites and music.

## D-073 Leaving characters, nicknames and the character screen
- **Leaving characters:** the game's exit routes end just outside the PC's 16 x 12 tile view, where the event is then removed. The 3DS shows 25 x 15 tiles, so they stopped and vanished in plain sight. `World` now carries the walk on for show (`ExitWalk`) until the character is off the 3DS screen. The event itself stays where the script put it, so scripts and collisions are unchanged. At a wall the character waits and fades once the event is removed; on a doormat or at the edge of the map it fades right away. A character the script moves again later isn't leaving and is left alone.
- **Nicknames:** 6.9.5 only asks for a nickname when a Pokémon is given (`pbNicknameAndStore`), not after a catch. The port asks after both, and the party menu has Nickname for later. Up to 16 characters; an empty name or the species' own name removes the nickname. Pokémon handed back by the police officer keep the name they had.
- **Character screen:** New Game asks for name and gender on one screen and confirms with "Is this information correct?", like the game's own. The default names are Red and Green. The age, skin and hair choices are left out, because the port doesn't draw those yet; the age is the game's default of 10.
- **Why (2026-12-21):** all three were requested.


## D-074: Held items work in battle

- **What works:** every item the game has a battle handler for (`src/battle/items.cpp`), such as berries, Leftovers,
  Life Orb, Choice items, gems, plates, Focus Sash, orbs, seeds, Quick Claw, Exp. Share, Lucky Egg, Macho Brace,
  Amulet Coin and Smoke Ball. The moves about items work too: Fling, Natural Gift, Knock Off, Thief, Trick, Bestow, Bug
  Bite, Incinerate, Recycle, Embargo and Magic Room, and so do Harvest, Pickup, Frisk and Unburden. Trainers' AI takes
  items into account.
- **After the battle** the party holds what it held before. A berry or other item that was used up is gone, unless the
  Bag has another one, which the Pokémon then takes: that is Infinite Fusion's own rule.
- **Checked** with `battle_golden.rb --items [A,B]`, which gives three in four Pokémon an item; `make battle-golden`
  runs it with and without `--ai`.
- **Differences on purpose:** the game also takes the foe's used up item out of the player's Bag; here only the
  player's own items do that. Incinerate shows the name of the item (the game leaves it blank). Eviolite only counts
  evolutions that are in the exported species.
- **Left out:** form-changing items (Mega Stones, Arceus's plates as forms, Primal orbs), Cheek Pouch, Symbiosis,
  Magician and Pickpocket. Wild Pokémon and trainers don't hold items yet, because the packs don't have them; they
  come with the next change to the packs. `kConverterVersion` stays at 5: nothing needs converting again.


## D-075: Celadon City, the Game Corner and items on wild Pokémon

- **Story:** 51 more maps have their sprites, trainers and music (`kStoryMaps`): Route 7 and the underground path,
  Celadon City with its houses, café, hotel, Department Store and gym, the sewers, the Rocket hideout and the Rocket
  missions given there.
- **Game Corner:** the rules are in `src/world/minigames.cpp`, the screens in `src/screens/games.cpp`, the game's own art
  in the `GART` record. The slot machine is on the top screen with its buttons below; Voltorb Flip's board is on the
  bottom screen, to play by touch. Coins are saved in a `COIN` section.
- **Messages:** `\ch[variable,cancel,choices]` shows its choices (it was dropped before), and `\G` and `\CN` show the
  money or coins in a corner.
- **Script fixes:** choices that don't follow a message now answer their script (it waited forever), and an autorun
  page without commands no longer keeps the next one from starting.
- **Held items:** `SPEC` has the three items a wild species may hold and `TRNR` what each trainer's Pokémon holds.
  A wild fusion takes each of the three from either half, as the game does.
- **Moves:** Solar Beam, Substitute and Roost, which Celadon teaches, and Surf, Whirlpool, Fly, Dive, Bounce, Razor Wind,
  Sky Attack, Skull Bash, Freeze Shock and Ice Burn, with their AI scores. All match the game in `battle_golden.rb --moves`.
- **Simplified:** double battles with a partner (Erika, the grunts) are fought alone and as single battles (D-046).
- **Left out:** the clothes and hat shops, the hair salon, Trainer Card backgrounds, the town map on walls, the Poison
  type expert, and the hotel's check for a complete Pokédex.
- `kConverterVersion` is 6: consoles convert again.

## D-076: Pokémon Tower to Fuchsia City, and the Safari Zone

- **Story:** 49 more maps (`kStoryMaps`): the upper floors of Pokémon Tower and Mr. Fuji, Routes 12 to 18 with their
  gates, the Cycling Road and the creepy house, Fuchsia City with its hotel and gym, and the Safari Zone.
- **Silph Scope:** the tower's ghosts let you pass only while it is worn, as in the game. Using it from the Bag puts it
  on or takes it off, because the game's Outfit menu isn't here yet.
- **Safari Zone:** 600 steps and 30 balls (`GameState::safari_*`, saved in a `SAFA` section). Wild battles there run
  `Battle::start_safari` (`src/battle/safari.cpp`, from `PokeBattle_SafariZone`): ball, bait, rock or run, with the
  player's Pokémon staying out. The dock and the START menu show the steps and balls left, as the game's signs say.
  Running out of either ends the game outside the gate. This battle has unit tests but no golden test against the game.
- **Moves:** Return, Hurricane, Sky Uppercut, Foul Play, Wish, Tailwind, Perish Song, Grudge, Destiny Bond, Nightmare and
  Quash (which always fails in a single battle), with their AI scores. All match the game in `battle_golden.rb --moves`.
- **Creepy house:** variable 5 holds the dolls that have appeared as bits, not as the game's array.
- **Left out:** the Hidden Ability hint names no place (the game picks a new route every day; the port doesn't yet), the
  Bug and Ghost type experts, the hair salon, eggs, and the check for a complete Pokédex.
- `kConverterVersion` is 7: consoles convert again.

## D-077 Saffron City and Silph Co.
- **Decision:** 48 more story maps: the toll gates, Saffron City with its bar, club, hotel, dojo and gym, and Silph Co.'s eleven floors. Every game now starts with the version switches the intro map (295) sets, and older saves get them on Continue: without 825 (V 5.1) Silph Co. leads to an earlier version's top floor. `optionsMenu` lists (the lift) show up to 12 choices in three columns. `setPrice` prices hold for the next Mart (`GameState::mart_prices`). `type_expert_battle` is rewritten message by message into calls (`typeExpertSay`, `typeExpertFight`, ...) around the existing team picker; the expert's Pokémon take the team's highest level. Miguel's `customTrainerBattle` passes its species in `BattleRequest::custom`. The six special balls (Gender, Boost, Ability, Virus, Shiny, Perfect) work as in `New Balls.rb`; Pokérus is read from the Virus Ball the Pokémon is in. Moves 052, 054 and 11F are new. The resident data arena is 8 MB instead of 3 MB, because the sprite index had outgrown it and every Pokémon showed as "?".
- **Why:** these are the pieces the city's events need. The band's other seven recordings are 72 MB, so only the first one is converted until their quest is in the story.
- **Known gaps:** hair and dye shops, the Boutique's Pokémon-inspired outfits, the train to Johto, the partner battles against the gate guards and Giovanni (fought alone, D-046), and the Copycat girl keeping her own look.

## D-078 Cinnabar Island, Seafoam and Mt. Ember
- **Decision:** 40 more story maps: Routes 19 to 21, the Seafoam Islands, the Power Plant, Cinnabar Island with the Pokémon Mansion, lab and gym, and the Seagallop chase through Offshore Road to Kindle Road and Mt. Ember. The game's three-way fusions are species numbered from 999999, which don't fit the packs' `u16` ids, so `SPEC`, `MIDX` and `Pokemon::body` number them from 60000 (`base_number`, `base_id`); Giovanni's bird (`BIRDBOSS_1` to `_3`) uses the game's one picture for all three. `pbTransferSurfing` keeps the player on the water across a map change, and scripts wait for the transfer. The fossil and nature menus and Blaine's quiz are rewritten into natives. Sky Drop (move 0CE) and Wonder Guard are new; a fusion with Wonder Guard has 1 HP, as in `adjustHPForWonderGuard`. The dock's map shows the part around the player when a map is larger than its panel, at the same 1:1 scale.
- **Why:** these are the pieces the chapter's events and trainers need.
- **Known gaps:** the hair shop, eggs, the weather on Kindle Road, battles against several Pokémon at once (fought one at a time, D-046), the ship scene in the deep sea (map 570), the Ruby Chamber, Ember Spa and the other Sevii Islands. Some abilities, such as Huge Power, Rough Skin and Sand Stream, still do nothing.

## D-079 Viridian Gym to the Pokémon League
- **Decision:** 20 more story maps: Giovanni's gym in Viridian City, Viridian River, Route 23 with Victory Road, and the Pokémon League with the Elite Four, the Champion, the Hall of Fame and the credits. Boulder switches ask whether a boulder stands on them (`boulderAt?`). The move relearner is a native that lists the level-up moves in pages. `pbHallOfFameEntry` becomes `hallOfFame`, which opens `src/screens/hall_of_fame.cpp` (the team one by one with its cries, then the record), and the ending rolls the same credits screen as the title; both cover the whole top screen. The event command "Open Save Menu" opens the save card. Snore and twelve abilities are new: Competitive, Cursed Body, Fluffy, Huge Power, Pure Power, Iron Barbs, Rough Skin, Magma Armor, Prankster, Sand Stream, Shadow Tag and Super Luck. All match the game in `battle_golden.rb`.
- **Why:** these are the pieces the main story's ending needs. Every trainer stays at the first League tier, because the rematch teams would add many species to the sprite pack (changed in D-091).
- **Known gaps:** League rematch tiers, the optional custom battles in the League lobby, the PC's Hall of Fame records, the Champion ribbon, relearning moves the Pokémon knew before (only level-up moves are listed), Mt. Silver, eggs, and battles against several Pokémon at once (fought one at a time, D-046). Some abilities still do nothing, such as Truant and Disguise.
- **Test data:** a partial copy of the game without `Data/sprites/CUSTOM_SPRITES` converts without an error, but every fusion then gets its autogenerated sprite and no artist. Check that `pif_convert` reports thousands of artists.
- `kConverterVersion` is 10: consoles convert again.

## D-080 Later conversions keep the sprites they already have
- **Decision:** `sprites.stamp` records what `mons.pak` was made from: `kSpriteVersion`, the game files' version and sizes, the pack's size and its species. When a newer app converts again and only the species list grew, `SpriteExport` copies the sprites it has byte for byte and decodes the new ones; with the same species the pack is kept. The old pack stays until the new sprites are ready, so cancelling keeps it. `pif_convert` starts from nothing unless it gets `--reuse-sprites`.
- **Why:** each app update raises `kConverterVersion`, and with 352 species the sprites are most of the conversion's time. On a PC a conversion with unchanged species skips over two minutes of sprite work.
- **Rule:** bump `kSpriteVersion` when the sprite converter's output changes for the same species and game files.
- A conversion made before this version has no `sprites.stamp`, so its sprites are made once more.

## D-081 The Sevii Islands
- **Decision:** 63 more story maps: Knot, Boon, Kin and Chrono Island with their harbors and houses, Treasure Beach, Bond Bridge, Berry Forest, Brine Road with its shipwreck, Resort Gorgeous, the Water Labyrinth, the Rocket Warehouse, the P2 Laboratory, the Ruby Chamber, Ember Spa, Birth Island, Navel Rock, Sky Pillar and the dream version of Pallet Town. Bridges are the game's own `setBridge`: while it is on, the player stands on the bridge tiles, and the save keeps it. Falling boulders, the red heat tone, and falling through Sky Pillar's cracked floor are natives (`fallThrough` looks for an open tile below, where the game retries forever). The Pokémon Appreciation Club, the Triple Battle Lounge and Selphy's wish pick their Pokémon from the converted species. Belly Drum and Merciless are new, and Belly Drum matches the game in `battle_golden.rb`.
- **Sprites:** the species scope also reads `pbWildBattle(:X` in common events the story maps call, because Sandygast only appears in one (the sand piles). That makes 396 species.
- **Why:** this is the first part of the game after the credits.
- **Known gaps:** Dive, and so the Sapphire Cave and the underwater maps; weather; the Move Expert and Kin Island's hair salon, who say they aren't in this version yet; Trainer Card backgrounds; the dark in Berry Forest; roaming Pokémon on the map. Several opponents or wild Pokémon at once are fought one at a time (D-046), so the lounge gives random fusions without its egg group theme. One Boon Island door leads to map 613, which the game's files don't have. Truant and Disguise do nothing.
- `kConverterVersion` is 11: consoles convert again, and keep the sprites they have (D-080).

## D-082 Diving, the Sapphire Cave and the Sealed Chamber
- **Decision:** 26 more story maps: the underwater maps, the Sapphire Cave with Kyogre, and the submerged temple with the Sealed Chamber and Regigigas. As in the game, A on deep water asks to dive, with nine badges and a Pokémon that knows Dive, or with the Scuba Gear. A underwater asks to surface where the map above has deep water. Map packs carry a `DIVE` record for this: the map below, the map above, and one bit per tile of the map above. It is made by the converter, because the runtime can't afford to load the map above just to look at one tile. `GameState::diving` is saved with the other vehicles, and the player atlas gained the diving sheets.
- **Sealed Chamber:** the puzzles in `RegiPuzzles.rb` are natives. Its doors keep the Pokémon put into them (`GameState::door_mons`, save section `DOOR`). The clues are pictures of braille, and event pictures aren't drawn, so the message box shows what they spell; the Regi Tablet isn't needed to read them.
- **Fixed on the way:** an event drawn with a map tile blocked its own movement, so such boulders couldn't be pushed. The game skips the event that asks (`passable?`'s `self_event`). A Pokémon can no longer be taken from the party when it is the last one able to fight (`remove_pokemon_at_index`).
- **Known gaps:** the moving light underwater and event pictures in general (added in D-095 and D-094). Three maps in the game's metadata dive to maps it doesn't have, so they count as shallow. Nothing leads to the underwater maps 162, 220 and 229 in the PC game either, so they stay out of the story list.
- `kConverterVersion` is 12: consoles convert again, and keep the sprites they have (D-080).

## D-083 Johto, part 1: Goldenrod
- **Decision:** 36 more story maps: Goldenrod City with its gym, department store, Radio Tower and tunnel, Route 34, the way through Ilex Forest, and Pinkan Island. The rest of Johto follows in later parts.
- **Radio Tower quiz:** "Guess That Fusion" is native (`world_goldenrod.cpp`). It differs from the game in five places: the bonus for a perfect round is really added (the game announces it and forgets it); "No" when asked about quitting goes on (the game quits either way); giving up is worth 0 points, as its text says; the wrong answers share a type rather than an egg group, which the packs don't carry; and in the advanced mode the name is typed on the keyboard.
- **Wonder Trade:** offline, as in the game. The partner is named after a sprite artist or from a fixed list. The Pokémon received has no random nickname, and there are no rules for eggs, which the port doesn't have.
- **Pinkan Island:** the party and the Bag are put away for the trip and come back at its end (`GameState::keep_party`, save section `TRIP`). Losing there returns the player to the dock. A Pokémon caught with a full party offers to release one, as in the game.
- **Eusine's trade:** the Pokémon lent to him is saved in its own section, `EUSI`. A fourth entry in `DOOR` would have made existing saves unreadable.
- **Points shop:** the Mart screen can take its prices from a variable instead of money.
- **Fixed on the way:** an event-touch event under the player now starts once after a transfer, as in the game (`check_event_trigger_auto`). A gift with a full party goes to the PC; before, it was lost.
- **Known gaps:** the art gallery (its door says it is closed), hats, hair and clothes, eggs, online trading and Showdown export. Those say they aren't in this version yet. The region map isn't shown.
- `kConverterVersion` is 13: consoles convert again, and keep the sprites they have (D-080).

## D-084 Johto, part 2: Violet City and Azalea Town
- **Decision:** 76 more story maps: the National Park, Routes 27 to 37 around Violet City, Azalea Town, Cherrygrove City and New Bark Town, with the Sprout Tower, the Union Cave, the Slowpoke Well, the Ruins of Alph, the Dark Cave, the Tohjo Falls and the Sinjoh Ruins. The gates to Ecruteak City and Blackthorn City open onto maps whose story follows in part 3.
- **Script calls** for these maps are in `world_johto.cpp`: the letter puzzles of Azalea's gym and the Ruins of Alph, lists of items kept in a variable, and the checks Eusine and the monk of Violet City make.
- **Hidden Chamber:** the plate in the basket sets the type of Hidden Power taught there. `Pokemon::hidden_power` keeps it and shares a byte with the gender in the save file, where those bits were 0 before, so existing saves still load. The plate is chosen from a paged list, because a text variable can't hold 17 names.
- **Different from the game:** Eusine also accepts the fused Raikou and Suicune (the game looks for it under an old number), and the League champion's list of deeds in New Bark Town has its first four lines only.
- **Known gaps:** Pokémon that roam (Entei, and the fused Raikou and Suicune once they have fled), Pikachu's Adventure (its maps aren't in the game files either), mystery gifts, and the Dittos of Eusine's collection turning into the player for a moment. The Hidden Chamber's trader never appears in the PC game, and so not here.
- `kConverterVersion` is 14: consoles convert again, and keep the sprites they have (D-080).

## D-085 Johto, part 3: Ecruteak City to Blackthorn City, Mt. Silver and the Cerulean Cave
- **Decision:** 73 more story maps (608 in all): Ecruteak City with the Burned Tower and the Bell Tower, Mahogany Town with the Lake of Rage and the Ice Mountains, Blackthorn City with the Dragon's Den, Mt. Silver up to its last battles, and the Cerulean Cave.
- **Script calls** for these maps are in `world_johto.cpp` (the vanishing floor of Ecruteak's gym, the statues sliding in Mahogany's gym) and in `rewrites.inc` (Blackthorn's boulder holes, the falls through the Burned Tower).
- **Three at once:** the last battle on Mt. Silver is against three Pokémon. They are fought one after the other (D-046), each shown with the picture the game draws for all three, and no ball can be thrown at them.
- **Three-way fusions by name:** a script that names one (`:SILVERBOSS_1`) now gets its game id. It got the pack number before, which was then read as an ordinary fusion.
- **Different from the game:** the Dragon's Den moves its Pokémon around at random; here they never land on the player.
- **Known gaps:** Pokémon that roam, pictures shown by events (the Bell Tower's pillar, the snow on Mt. Silver), and Trainer Card backgrounds. Olivine City is unfinished in the PC game and nothing leads there.
- `kConverterVersion` is 15: consoles convert again, and keep the sprites they have (D-080).

## D-086 Mt. Moon Summit, the moon islands and Crimson City
- **Decision:** 23 more story maps (631 in all): Mt. Moon Summit with its observatory and telescope, the Moonlit Forest with Halfmoon, Newmoon and Fullmoon Island, Crimson City, and places passed over so far (Bill's garden, Cyberspace, the Pokémon Academy, the Radio Tower's upper floor, the gate at the Viridian Forest, a corner of the Rock Tunnel).
- **Buttons in scripts:** `Input.trigger?` and `Input.press?` now answer for the A button, the B button and the D-Pad. Ctrl still reads as never held. The telescope and the Magikarp race need this.
- **Switch 815** (`SWITCH_LOCK_PLAYER_MOVEMENT`) now stops the player from walking, turning only. Without it the player could walk away from the Magikarp.
- **Known gaps:** the telescope's round frame and the puddle ripples aren't drawn. The academy names the Wiki's address instead of opening a browser.
- **Still left out:** the Battle Factory, the Battle Tower, the Fighting Arena, the museum's art gallery and the Secret Garden with its egg.
- `kConverterVersion` is 16: consoles convert again, and keep the sprites they have (D-080).

## D-087 The Battle Factory and the Battle Tower
- **Decision:** 7 more story maps (638 in all): both lobbies and arenas, the Factory's rental room and the Prize Exchange. The game's `BattleChallenge` is native (`world_frontier.cpp`): seven battles in a row, trainers picked by the streak, Level 50 and Open Level, six rentals to pick three from, swaps, streaks and Battle Tokens. A new `BTTR` record in `data.pak` holds the 300 trainers. The run and the records are saved in the section `BTFR`.
- **Teams** are made the way the game makes them: random fusions with a custom sprite, or any fusion after a talk with the Factory's machine, within the base-stat range the Tower sets for each round. Battles give no EXP, no money and allow no items, and the party is restored after each one.
- **Rest** saves at the counter and returns to the title screen (event command 354). Continuing there goes on with the next battle.
- **Different from the game:** the Tower's guide only acts while the switch "Starting over" is on, which in the PC game takes one blackout, or the player is stuck in the arena. Starting a Tower challenge turns it on, and the end turns it off. The game's autosaves at the start and end are left out. There is no recording of battles, so nobody offers it.
- **Trainers with a team from a script** now work under any name. Only their class has to exist.
- **Known gaps:** double battles are fought as singles (D-046), and the Prize Exchange's tutor can't teach egg moves yet.
- **Left out:** the Fighting Arena (546). Its scripts call a `createPokemon` that the game's own files have commented out, so it stops with an error in the PC game too.
- `kConverterVersion` is 17: consoles convert again, and keep the sprites they have (D-080).

## D-088 The art gallery
- **Decision:** 2 more story maps (640 in all): both floors of Goldenrod's art gallery. Each day one sprite artist hangs six of their sprites, may visit and battle, and after six visits the player picks the next artist. `world_gallery.cpp` does this. The upper floor's numbers are counted by the converter into a new `GALR` record, because the game reads its whole credits file (240,000 lines) for each question.
- **Artworks** come from `mons.pak`, so an artist needs six sprites there to be featured. An artist's totals count everything they drew.
- **Different from the game:** the next artist and the Pokémon to look up are typed on the keyboard, because the game's lists have thousands of entries. Part of an artist's name is enough. The label by the last frame works; in the game it stops with an error.
- **Known gaps:** the visiting artist has a fixed look instead of clothes made from their name. The flags on the upper floor are described but not drawn, and can't be bought, because the port has no Trainer Card backgrounds.
- `kConverterVersion` is 18: consoles convert again, and keep the sprites they have (D-080).

## D-089 Eggs, breeding and the Secret Garden
- **Decision:** 1 more story map (641 in all), the Secret Garden, and what its egg needs. An egg is a `Pokemon` with `egg_steps` left and the nickname "Egg". `Pokemon::able()` is false for it, the selection screen never offers it, and event conditions skip it. `mon/breeding.cpp` ports the Day Care's compatibility and egg (moves, IVs, nature, ability, Poké Ball, items, fused parents), and `World::step_eggs` the hatching.
- **Data:** `EGGS` has the egg groups, steps, egg moves and first form of each species; `EGGI` the egg pictures at half size, the game's own pixel grid. They are in `data.pak`, so consoles keep the battle sprites they have.
- **Hatching** waits for the end of an event, then plays the game's scene and asks for a nickname as for a gift.
- **Egg Move Teacher:** works like the Move Relearner's list.
- **Different from the game:** a species' first form is used only if this build has it. Thirteen lines stop later than in the game, such as Roselia (no Budew) and Lucario (no Riolu), because each more species adds about 900 fusion sprites. An egg has no summary; the party screen and the PC say how close it is to hatching.
- `kConverterVersion` is 19.

## D-090 Weather and roaming Pokémon
- **Decision:** the maps' weather, events that change it, and the five Pokémon that roam (`Settings::ROAMING_SPECIES`): Entei, the fused Raikou and Suicune, the two Latios and Latias fusions, and Feebas. No new maps (641).
- **Weather:** `world_weather.cpp` rolls it when the player comes to a map, as `Events.onMapChange` does. `WeatherFx` (`world/weather.cpp`) moves the particles by the game's rules at half its scale, so the pictures keep the game's pixel grid; the app only draws them. Weather goes into battles too, with its opening message.
- **Roaming:** each Pokémon has a route, moves half of the time when the player enters a place with another name, and brings its weather. Met in place of a wild Pokémon, it flees at its first chance and is as hurt as it was left next time. The Weather Tracker works from the Bag.
- **Checked:** `battle_golden.rb --weather` starts battles in the overworld's weather and lets some wild Pokémon flee: no difference from the game's own engine.
- **Data:** `WTHR` in `data.pak`, `MWTH` in the maps that have weather, and Latias and Latios as species (about 1,800 more fusion sprites on the console, the rest are kept).
- **Different from the game:** wind stays visible across the screen, where the game's fades out within a few frames. A storm's rare bolt of lightning is only its flash. The tone is an overlay, as for events. Fog has no picture, and no map used here has it.
- **Not needed:** no map has soil to plant berries in, and no species in this build evolves by the weather.
- `kConverterVersion` is 20.

## D-091 League rematch ranks
- **Decision:** the League's five rematch ranks. After the Hall of Fame the next rank unlocks, the League's gate asks which rank to play, and the Elite Four and the Champion pick a random team from that rank's pool (`World::league_battle`, `world_league.cpp`): level 50, 60, 70, 80 or 100 plus each Pokémon's own offset, six Pokémon from rank 3, and the rival's starter always with the Champion. No new maps (641).
- **Data:** `E4RM` in `data.pak` holds the pool, the game's `E4_POKEMON_POOL`. It adds 14 species (460 in all), about 13,000 more fusion sprites on the console; the rest are kept.
- **Moves and abilities:** the pool uses 11 moves and 5 abilities the battle engine didn't have: Aurora Veil, Clanging Scales, Final Gambit, Freeze-Dry, King's Shield, Memento, Metal Burst, Mind Blown, Phantom Force (with Shadow Force), Sleep Talk and Spectral Thief; Dazzling, Moody, Pickpocket, Pixilate and Poison Heal. Drizzle, Queenly Majesty, Solid Rock, Teravolt and Turboblaze came with them. `battle_golden.rb --moves` and the new `--abilities` show no difference from the game's own engine. `pif_battle_golden data.pak --coverage` now lists what the pool still misses.
- **Different from the game:** rank 4 unlocks after rank 3. In the game it also takes 16 gym leader rematches in the Fighting Arena, which doesn't work there (D-087), so nobody could reach ranks 4 and 5.
- **Known gaps:** Illusion, Disguise, Stance Change and Shields Down have no effect (all but Shields Down: D-093).
- `kConverterVersion` is 21.

## D-092 Items in battle
- **Decision:** the Bag works in battle, for the player and for trainers. `src/battle/battle_items.cpp` holds one table of the items with a battle effect: HP and PP medicine, status cures, Revives, the game's food, the flutes, X items, Dire Hit, Guard Spec. and the dolls that end a wild battle. It replaces the "Poké Balls only" rule of D-040.
- **Screen:** the Bag panel shows only items that work in battle, in pages for HP/PP, status, battle items and balls (L and R change the page). Wild battles open on the balls. Medicine then asks for the Pokémon, and an Ether for the move.
- **Trainers:** a `TRNR` record now carries the trainer's items (see FORMATS.md); 72 of the game's trainers have some, at most 4. League rematch trainers carry 2, 4 or 6 Full Restores by rank. As in the game, a trainer only ever decides to use HP medicine, so status cures and X items they carry stay unused.
- **Checked:** `battle_golden.rb --bag`, alone and with `--ai`, shows no difference from the game's own engine. Where a trainer is given an Ether, a doll or the Poké Flute the game's own script stops with an error; no trainer in the game carries one.
- **Same as the game:** some drinks (Skinny Latte, Beer) have no battle effect in its scripts, so the Bag doesn't list them in battle.
- `kConverterVersion` is 22.

## D-093 The missing moves and abilities
- **Decision:** every move in `data.pak` now works: the last 107 function codes, whether levels, TMs, tutors or eggs teach them, such as Snatch, Magic Coat, Beat Up, Present, Happy Hour, Healing Wish, Sketch and the terrain and group moves. Trainers score them as the game's AI does. 34 abilities join them, among them Illusion, Disguise, Stance Change, Imposter, Wimp Out, Magic Bounce, Truant, Protean, Contrary and Multitype. `pif_battle_golden data.pak --coverage` lists one ability left, and now counts every move in the pack rather than only level-up moves.
- **Checked:** `battle_golden.rb --moves` and `--abilities`, with and without `--ai` and `--items`, and the new `--species` for abilities tied to one species: about 7,500 battles without a difference from the game's own engine, except the foe's berries (here a trainer never takes a new one from the player's Bag). Metronome can't be compared, because the game draws from moves that `data.pak` doesn't hold.
- **Same as the game:** Simple Beam works on Pokémon with Simple or Truant, a busted Disguise is whole again after switching out, and Stance Change also swaps the special stats, and Beak Blast burns its own user when touched; that is what its scripts do.
- **Known gaps:** Shields Down (added in D-094).
- The packs are unchanged, so `kConverterVersion` stays 22 and nobody has to convert again.

## D-094 Event pictures, spreading darkness and hidden abilities
- **Decision:** events can show pictures (RPG Maker's Show, Move, Rotate and Erase Picture): Arceus's scene in the Sinjoh Ruins, the observatory's telescope, the dark halves of the Bell Tower, the glow on Mt. Silver's summit, the bars' dizziness and the nightmare's edges. `world::Pictures` moves them by the game's rules, `app::PictureLayer` draws them.
- **Data:** `PICT` holds the game's own PNG and JPEG files, 29 of them and about 1 MB, and the console decodes one when an event shows it (vendored `stb_image`, public domain). So neither exporter needs a JPEG decoder, and the photos stay small.
- **The wider screen:** pictures sit at half size around the same middle as the map. Those made for the game's whole 512x384 screen would leave the sides open, so the dark ones and the telescope's frame go on to the edges, the photos are enlarged and cut above and below, and the nightmare's frame takes the screen's shape.
- **Darkness over Kanto:** from the Pokémon Tower on, the quest darkens outdoor maps in four stages (`world_darkness.cpp`). It is night there all day, Flash works, and the music changes.
- **Hidden abilities:** one map at a time (variable 226, another every 1,500 steps) has wild Pokémon with any of their abilities, and so do four maps always. The Dream Mirror names the map once the player has been there; `MNAM` has the names. The TV bulletin about it belongs to the game's Hoenn mode.
- **Evolution:** by day (Tyrunt, Rockruff, Fomantis), by night (Amaura) and by day with an Oval Stone (Happiny). The script functions for the time of day now use the game's hours.
- **Shields Down:** Minior's Core Form is among the species. As in the game, the picture and the message change at once, the stats when something updates them.
- **Also:** parallel common events run while their switch is on, and events can hide the player.
- **Checked:** `battle_golden.rb --species MINIOR_M,MINIOR_C`, 600 battles, differs only in the ability after an evolution when `--abilities` forces one. The scenes were looked at in Azahar.
- **Known gaps:** blend modes and picture tones, which no picture here uses; the braille stays text; the Strange Plant's glow.
- `kConverterVersion` is 23.

## D-095 Ice, currents, waterfalls, fog and backdrops
- **Decision:** ice carries the player on until something stops them (Seafoam Islands, Ice Cavern, Mahogany's gym), currents carry them along (Water Labyrinth, Offshore Road), and Waterfall or the Jetpack climbs waterfalls, with ten badges. `world_slide.cpp`. A current flows to the one side its tile is open to.
- **Different from the game:** when an event starts on the ice, it runs first and the slide goes on after it. Where a current runs into a rock the game would hang; here the slide ends.
- **Backdrops and fog:** events put a picture behind the map (the sky over Celadon's roof, Cyberspace) or up to two fogs over it (Viridian Forest, the Pokémon Tower, the concert's lights, the light underwater). `world::Backdrop` belongs to a loaded map, `app::BackdropLayer` draws it. Fogs are twice as large in the game, so they are drawn pixel for pixel here. Fogs can be added or subtracted; the backdrop's colours can be turned, as the game does for the evening sky.
- **Data:** the pictures are in `PICT`, by folder and name.
- **Also:** steps in tall grass can be heard. The data arena grew from 8 to 10 MB.
- **Known gaps:** a save made on a fogged map gets its fog back from the map's events, which a few scenes only start later. A fog's tone only darkens it.
- `kConverterVersion` is 24.

## D-096 The map's small animations
- **Decision:** the map shows RPG Maker's animations: "!" over a trainer who has seen the player, rustling grass, dust where a ledge jump lands, splashes on water and in puddles, "!" for a fishing bite, the slash that fells a tree and the blow that breaks a rock, and those that events ask for (Show Animation, `playAnimation` in a move route). `world::MapAnim` keeps them, `app::AnimLayer` draws them.
- **Data:** `ANIM` holds 22 animations, those that events and the engine use; their pictures are in `PICT` as `Animations/<file>`, drawn at half size, and their sounds in `audio.pak`. An animation plays at 20 pictures a second, or at the number at the end of its name.
- **Timing:** a trainer now waits for the "!" to end before walking up, and a cut tree or smashed rock shakes before it goes, both as in the game. Trainers standing face to face with the player skip the "!".
- **Known gaps:** at most 24 play at once, and steps out of sight show none. Lt. Surge's trash cans have no bubble, because the game's own script for it names a variable that doesn't exist.
- `kConverterVersion` is 25.

## D-097 Camera moves, screen shakes and flashes
- **Decision:** RPG Maker's Scroll Map, Screen Shake and Screen Flash work. Events show another part of the map (66 maps do), and Arceus's scene and others shake and flash. `world::ScreenFx` holds them.
- **Same as the game:** the camera stays where an event left it until the player moves, and a second Scroll Map waits for the first. The camera's place is kept for the PC's smaller view around the same middle, so on maps whose edges stop the camera the two agree.
- **Also:** steps leave grass and splashes wherever the camera looks, not only around the player.
- **Known gaps:** background sounds (19 uses, five maps) and Stop SE are still ignored.
- `kConverterVersion` is 26.

## D-098 The Trainer Card and its backgrounds
- **Decision:** the START menu's top screen shows the game's own Trainer Card: background, name, money, Pokédex, time, badges (16 after the League) and the player from the front with the first Pokémon's ball. The card above the tiles opens the list of backgrounds to change it.
- **Buying:** the Trainer Card printers in the Poké Marts sell the backgrounds, some only in one city and some after a switch, for $250, then $500 more each time. The art gallery shows its flags now and sells them for $5,000, the banner for $10,000.
- **Data:** `CARD` lists the 129 backgrounds. Their pictures and the player's layers are in `PICT`, about 1.9 MB, so the data arena grew from 10 to 12 MB. Saves keep the owned ones in a `CARD` section; every save has at least the blue one.
- **Different from the game:** the text is white with a dark shadow instead of grey, which can't be read on the dark backgrounds at this size. "Saved" stands where the game has the day the player started.
- **Known gaps:** the player's portrait knows the starting clothes, the pajamas and Team Rocket's; the clothes and hat shops and the hair salon are still missing.
- `kConverterVersion` is 27.

## D-099 Clothes, hats and hair
- **Decision:** the player is drawn from what they wear, on the map (walking, running, cycling, surfing, diving), on the Trainer Card and in the shops: body, clothes, hair, second hat, hat, in the game's order and with its offsets (`Outfit_Offsets`). The default looks come out the same, pixel for pixel, as the sheets D-018 baked.
- **Where:** the clothes and hat shops (Celadon and the other department stores, Goldenrod, Mahogany), Goldenrod's six hat stalls, all hotel salons, the free ones at home, the wardrobe, the dye shops and dye kits, the boutique's designer and makeover. All use one touch screen (`screens/wear`) that shows the focused item on the player; nothing changes until it is bought or put on.
- **Data:** `WEAR` in `data.pak` lists 345 hats, 166 hairstyles and 209 pieces of clothing with prices and tags. `wear.pak` (12 MB) holds the game's own PNG files: decoding one when needed costs less than shipping sheets for every combination. A look's sheets are composed once, one per frame, and nine are kept in a 512x512 texture.
- **Scaling:** the art is drawn in blocks of 2x2 pixels, so half size takes one pixel of each block and never mixes colours. Dyes turn the hue after that, as `Bitmap#hue_change` does.
- **Saves:** section `OUT3` adds the second hat, hairstyle, its colour, skin and dyes. Older saves keep their look: whoever wore the default clothes wears the default hat.
- **New Game** also asks for skin and hair colour, with the game's defaults. Older saves keep the default body.
- **Different from the game:** a stall's three hats are kept as a random seed in its variable instead of a list. A dye belongs to the item, so changing hats keeps each one's colour.
- **Items:** the Favorite Outfit and the Team Rocket uniform change clothes from the Bag and back into what was worn before.
- **Known gaps:** hats found after battles, the date gifts in Celadon, and events that dress up as the player.
- `kConverterVersion` is 28.

## D-100 A Windows converter, with the parsing in a sandbox
- **Decision:** `PIF-3DS-Converter.exe` converts the game on Windows 10 and 11 (64-bit) with a double-click. It is the same `src/convert` as on the 3DS and gives the same bytes. Its window's process opens and writes files but never parses them; a second process parses them in an AppContainer with no rights. [PC_CONVERTER_SECURITY.md](PC_CONVERTER_SECURITY.md) has the threats, the design and the limits.
- **Why a sandbox:** the game comes as a zip from the internet, and the parsers are C++. Tests make a bug less likely; the sandbox makes one harmless.
- **No fallback:** if Windows can't make the sandbox, the converter stops. So it doesn't run on Windows 7 or 8, and under Wine only as a test build.
- **`src/convert/fs.h`:** every file the converter touches goes through four functions, which the worker swaps for requests to the window's process.
- **Hardening for every platform:** limits on sizes, counts and nesting (`limits.h`), and fixes for what review and fuzzing found: a read past a 16-bit palette, unbounded nesting in Marshal files and scripts, zip sizes believed before they were checked, a font that asked for 16 GB. Packs of the real game are unchanged.
- **Compiler:** mingw-w64 GCC from Ubuntu 24.04, because it builds on Linux next to everything else and gives the same file every time.
- **Not signed:** Windows warns on first use. A certificate costs money every year.
- `kConverterVersion` stays 28.

## D-101 Every sprite, and a sprite picker
- **Decision:** the converter takes every sprite in the player's own copy: the main sprite of every species and fusion, and every alternate drawing. The app never downloads sprites. This replaces the plan to convert fusions as they are met, or fetch them (C6 and C7 in [ON_DEVICE_CONVERTER.md](ON_DEVICE_CONVERTER.md)).
- **Size:** 390,953 sprites for 6.9.5 (332,358 main, 58,595 alternates) in a 401 MB `mons.pak`; all packs are about 780 MB. 16,300 drawings are listed by the game but not in its files (14,939 blank cells, 1,361 missing sheets), so they can't be converted.
- **Memory:** the sprite index is read from the SD card per Pokémon. Only a small table per head and the artists' names stay in memory.
- **Picker:** "Sprite" on the summary, and "Choose its sprite" before a fusion, show each drawing and its artist. The pick is saved with the Pokémon, one byte. Fusing, unfusing and evolving go back to the main sprite, because the letters belong to one species.
- **Resuming:** a console conversion that stops goes on from the last finished head (`mons.journal`, `mons.scratch`). Its length on a real New 3DS is still an estimate.
- **Too many shades:** a drawing with more than 255 colours and alpha levels is encoded again with solid or clear pixels.
- `kConverterVersion` is 29.

## D-102 The town map, and Fly outside battle
- **Decision:** the game's own map, at half size and never scaled, fills the bottom screen; the top screen names the place. It opens from the Town Map in the Bag, from the 22 maps with a map on the wall, and as the picker for Fly, Teleport and the Teleporter.
- **Half size without blur:** the game's two map pictures are drawn in 2x2 blocks that start one pixel in, so averaging four pixels would mix neighbours. The runtime keeps every other pixel instead (`keep_every_other`), which gives the original pixels.
- **Fly:** a Pokémon that knows Fly, Teleport, Dig or Flash gets a button in the party. Fly and Teleport need one badge and open sky, as on the PC, and land only in towns the player has been to. The D-pad goes to the next town that way, L/R through all of them, and touch picks the nearest one.
- **Hidden regions:** Johto and the Sevii Islands stay out of sight until the player has been there, as on the PC. The post-game map appears after the League.
- **Differences from the PC:** routes and caves show their own square, where the PC keeps the last town's. **Dig** works from the party (the PC game has no Dig outside battle here) and does what an Escape Rope does. Fly is refused on Pinkan Island, because the party and the Bag are kept at its harbour.
- `kConverterVersion` is 30.

## D-103 The full PC, and the items that did nothing
- **Decision:** the PC has the game's 40 boxes, names for them, and its commands: move, summary, fuse, unfuse, reverse, nickname, store, withdraw, held item, release, sort and jump to a box. A new catch goes to the box shown last, then to the first with room.
- **Three ways to tap** (Y or the button in the title bar), as the game's cursor has: open the menu, pick up at once, or mark two corners of a group to move, store or release together.
- **Release** asks once for one Pokémon and twice for a group. Eggs and the last Pokémon able to battle stay.
- **Saves:** `PCBX` slots now go up to 1,200 and `BOXN` holds the names and the last box. Saves with 8 boxes load unchanged. The save buffer is 512 KB, shared by loading and saving.
- **Splicers:** DNA Splicers and Super Splicers are used up by fusing and by unfusing, as in the game; D-055 kept them. Infinite Splicers never are. What both Pokémon held goes back to the Bag.
- **Items that work now:** Infinite Splicers, DNA Reversers, Ability Capsule and Secret Capsule, Incubators, Sacred Ash, Box Link, Poké Radar, Sleeping Bag, Odd Keystone, Coin Case, Exp. All, Strange Plant, Mist Stone, Slowpoke Tail.
- **Different from the game:** the Poké Radar names the Pokémon in a message instead of a banner. A fainted Pokémon can't be fused from the PC. The Secret Capsule gives the hidden ability, which upstream's code tries to do and doesn't. Strange Plant lights a dark place.
- **Left out:** box wallpapers, sorting by the day of the catch, and the Magic Boots. Those are a prize for the very end of the game that turns on its debug mode, which doesn't exist here.
- **Sprites:** a full box needs 37 at once, so the cache holds 48 (3 MB) instead of 16, which showed the wrong Pokémon from the 17th on. At most four are read from the SD card per frame.
- **Data:** three more map animations, for the Poké Radar. `kConverterVersion` is 31.

## D-104 The Pokédex
- **Decision:** the START menu has a Pokédex once Oak has given it: every species and fusion seen or owned in number order, a search by name or number, and a page for each with its category, types, size, entry and cry. A first catch opens its page, as in the game.
- **Entries:** all 82,929 that players wrote for fusions, with their names, from `Data/pokedex/dex.json`. An entry belongs to a drawing, so choosing another sprite on the page changes it. Fusions nobody wrote about get one put together from both halves' sentences, the way the game does it; "Another" makes a new one.
- **Data:** a new `dex.pak`, 18 MB, stays on the SD card and a page reads only its own rows. The converter packs the texts in the memory it read the file into, so the step needs less than the one before it. There is no Ruby twin.
- **START menu:** three columns, with the Pokédex and the town map (D-102, once the item is in the Bag).
- **Different from the game:** the whole entry fits on one screen, so it has no text pages. Sizes show metric and imperial together. The sprite chosen on a page is for looking only: the game changes it for the whole species, the port for one Pokémon from its summary.
- **Not in it:** the Area page, which the game skips too, and its search by type, colour and size.
- `kConverterVersion` is 32.

## D-105 Battle backgrounds and what moves look like
- **Decision:** battles have the game's own backgrounds, by map, ground underfoot and time of day, and play its 1,300 move, status and stat animations with their sounds. **Options** has "Battle effects" to switch the animations off, as the game does.
- **Data:** a new `battle.pak`, 10 MB. It keeps the frames as the game's editor saved them, so the app plays them by the same rules (20 frames a second, four kinds of placing, planes behind and in front). There is no Ruby twin. The sounds go into `audio.pak` (36 MB more).
- **Memory:** `PkmnAnimations.rxdata` holds about nine million values. `MarshalScan` reads them in place, because a node for each would take 650 MB. The step peaks at 59 MB on a PC, less than the Pokémon tables before it.
- **Pixels (D-028):** sheets are drawn in 2x2 blocks for a screen twice ours, so their cells are halved. Backgrounds are 512x288 and shown one pixel to one, cut to our 400x240; those drawn in blocks have their steps smoothed. Pokémon are moved, turned and tinted but never scaled.
- **Placing:** our screen is wider, so our Pokémon stand further apart than half the PC's distance. What sits on one of them keeps its distance from it, at half size; what flies between them is stretched to our places. Each stands on its base by the game's own offsets for its picture.
- **Colours:** the GPU blends one colour over a picture, so a tone is drawn as the picture's shape again, added or taken away. Greying out goes half of the way.
- **Different from the game:** Pokémon still rise out of the ground and sink into it when sent out, called back or beaten, without the thrown ball. A Pokémon that is hit flashes while its HP falls.
- **Also fixed:** a beaten Pokémon showed again for a frame, and the message before last flashed up between two others.
- `kConverterVersion` is 33.

## D-106 The app carries its own logo, and never the placeholder art by accident
- **Problem:** `build/meta/` is not in the repo, so a fresh checkout quietly built CIAs with the placeholder icon and banner. Packs converted by players also hold the game's own logo, not the chosen one.
- **Decision:** `make home-menu-art` also makes the launch screen logo, which is linked into the app and used before `data.pak`'s `LOGO`. Packs need no reconverting.
- `make`, `make cia` and `make cia-bundled` stop when the art is missing. `PLACEHOLDER_ART=1` builds with the placeholders; CI does, so it needs no download.
- `LOGO=` in `make export` still sets the pack's logo, which shows only in a placeholder build.

## D-107 A start-up that fails says why
- **Problem:** a real New 3DS didn't detect a complete, correct packs folder. The same CIA and packs start in the emulator, and the cause on the console isn't confirmed. The app gave no way to tell: when the game could not reserve its memory, it said to copy the packs, even with all of them there.
- **Decision:** the failure screen gives the real reason, and `sdmc:/3ds/pif3ds/startup.log` records the memory, what the packs folder holds and the result of each start. The screen for missing files names the packs folder first, says what is in it, and A looks again.
- **Memory:** the game reserves 40 MB at start-up, up from 18 MB in the last build known to run on that console. That can't fit in the 64 MB of the Old 3DS memory mode, which gives exactly the symptom above in the emulator. That mode is now 96 MB, which starts there. The New 3DS mode stays 124 MB. The target is still New 3DS only.

## D-108 The game fits in 64 MB
- **Problem:** one real New 3DS gives the app 64 MB, although the CIA asks for 124 MB in the New 3DS mode and 96 MB in the Old 3DS mode. Its `startup.log` screen showed a 25 MB heap; the game reserved 40 MB of it, so it could not start. What overrides the CIA's settings on that console is not known.
- **Decision:** the game runs in 64 MB whatever the console decides, with the same memory layout in every mode.
- **Maps:** the seven slots had 4 MB each. They now share 13 MB, and each map takes what it needs. The most is Kindle Road (559) with its six neighbours, 11.5 MB. If the free memory is in pieces, the neighbours are loaded again next to each other. `make map-check` walks between all connected maps and fails if one doesn't fit.
- **The rest:** `data.pak` and the sprite authors have 8 MB (7 used). The linear heap, for textures and sound, is 28 MB instead of 32.
- **Not possible in 64 MB:** converting on the console, which needs about 60 MB of heap. The setup screen says so and names the Windows converter.
- `startup.log` also has the memory mode and what is used after the start.

## D-109 Players convert on a PC
- **Decision (2026-12-23):** the README and player docs describe converting on a PC only. Converting on the console is no longer documented for players.
- **Why:** it needs about 60 MB of heap, which a console that gives the app 64 MB doesn't have (D-108), and a PC takes minutes.
- **Not changed:** the app still contains the on-console converter and its setup screen.

## D-110 Every Pokémon the player gets is in the Pokédex
- **Problem:** the starter wasn't in the Pokédex. A gift Pokémon was registered only when a full party sent it to the PC, not when it joined the party. The rented Pokémon of the Team Rocket mission wasn't registered either.
- **Decision:** `GameState::register_owned` enters them as seen and owned, as `pbNicknameAndStore` does on the PC.
- **Old saves:** loading a save enters every Pokémon in the party, the PC boxes and the Day Care. Eggs and Battle Factory rentals don't count.
- **Wild Pokémon** counted as seen only once caught. They now do as the battle starts, as in `pbSetUpSides`, with or without the Pokédex in the bag. Saves never recorded the earlier encounters, so those have to be met again.

## D-111 The HOME Menu banner is 3D
- **Decision (2026-12-23):** the HOME Menu banner is the DNA Splicer model under the Infinite Fusion logo (`make home-menu-art` builds it with `tools/meta/gen_banner.py`). It passed on a real New 3DS. `BANNER_3D=0` builds the flat logo banner.
- **What it took:** the first try crashed the HOME Menu (blank mesh node names, a stale bone lookup tree) and the second drew one frame and froze it (a blended logo, mono 22 kHz sound), as other homebrew banners did before (3dsDL, pokeplatinum-3ds, CBC for YANBF). The rules are in `gen_banner.py`, and the build checks them.
- **The turn:** the HOME Menu turns 3D banners by itself, so the banner adds no turn of its own.
- **Testing changes:** build with another `APP_UNIQUE_ID` and `APP_TITLE`, so a bad banner can be deleted in FBI without touching the app.

## D-112 The thrown ball is the game's, and hits the Pokémon
- **Problem:** the ball was three rectangles, and its arc ended below and right of the wild Pokémon, behind the player's HP box.
- **Decision:** `screens/ball_throw` follows `PokeballThrowCaptureAnimation`: in from the player's corner to the middle of the Pokémon's picture, open, shut, a drop with three bounces, the shakes, and then it bursts open or stays on the ground. A caught Pokémon no longer shows again behind "Gotcha!".
- **No scaling or turning of pixels:** the ball's own eight pictures make it spin. The Pokémon goes in and out as a shrinking or growing circle of its picture, at 1x.
- **Packs:** `PICT` gets each ball's `/thrown` and `/open` pictures (about 100 KB) and `audio.pak` five more sounds. Packs from before still work: they show a plain red and white ball and lack those sounds.
- `kConverterVersion` is 34. Only `data.pak`, `audio.pak` and `convert.stamp` differ.

## D-113 Menu music and D-pad moves
- **No title music:** IF 6.9.5 picks its title track with `Settings::KANTO ? "Pokemon Red-Blue Opening" : "title_screen"`. The converter only read a plain name, so the packs had no title track and the launch screen, the main menu and the character screen were silent. It now takes the first name on that line that the game folder has.
- **No cursor sound:** the game's system names no cursor or cancel sound, and Essentials then plays its own (`GUI sel cursor`). The converter does the same now.
- **Packs from before** still work: those menus play Pallet Town's music, which every pack has, and the cursor stays silent.
- `kConverterVersion` is 35. Only `audio.pak` and `convert.stamp` differ.
- **D-pad:** the 45° cone from a button's centre jumped over buttons: Down on the character screen went from Name to Confirm, and in battle from Fight to Run. A move now goes to the nearest row that shares some width with the button, there to the one most in line, and the opposite direction goes back where the move came from. Left and Right stay in their row.
- **Lists** (Bag, Mart, Trainer Card, clothes): Down on the last entry goes on to the buttons below instead of back to the top. Before, Give in the Bag could only be touched.

## D-114 Double, triple and partner battles
- **Decision:** the engine now holds up to three Pokémon on each side, two trainers per side and twelve party members per side, instead of fighting such battles one Pokémon at a time (D-037, D-046). Even battlers are the player's side, odd ones the foe's, as upstream.
- **Checked against the game:** `battle_golden.rb --sides` plays battles of one to three a side, with partners and paired trainers, in the game's own engine. Every move and ability was run this way, with the trainer AI, items, EXP, catching and weather: no differences.
- **Which battles:** `setBattleRule` sizes, `pbTrainerBattle`'s double flag, `pbDoubleTrainerBattle`, `pbDoubleWildBattle`, `pbTripleWildBattle`, `pb1v3WildBattle`, Giovanni's birds ("birdboss"), the Tower's and Factory's double modes, the Triple Battle Lounge, and two trainers who spot the player at once: the first waits, the second one's event starts the battle, and both count as beaten. In tall grass a second wild Pokémon joins three times in ten.
- **Partners** (`pbRegisterPartner`: Lance, Erika, Fuji, the rival) fight along in every battle with two or more foes, and in all wild ones. They pick their own moves. Everyone is healed after each battle. The partner and their party are in the save (`PRTN`, only while there is one), so `kSaveVersion` stays 1.
- **Screen:** three smaller HP boxes per side, sprites staggered at 1x, and a page that asks who to aim at when a move can choose. The second Pokémon's Run button is Back. The middle Pokémon of a triple can be swapped with Shift.
- **Shared pictures:** Giovanni's birds and Mt. Silver's three are one drawing each. The middle one carries it, and it stands until the last of the three is down.
- **Different on purpose:** a foe's used-up held item is not taken from the player's Bag (a bug in the game), the rival is called what the player named him when he is the partner, and a partner sits out a battle that has only one place on the player's side, where the game stops with an error.
- **Not here:** partners and followers do not walk behind the player.
- **Packs:** `TRNR` has the partners and the second trainer of each pair, who were missing. `kConverterVersion` is 36. Packs from before still work, but those trainers are then not found.
- **HP boxes:** from the top in the order the Pokémon stand from the left, on both sides. The foes' first Pokémon stands rightmost, so its box is the lowest (console test, 2026-12-26).

## D-115 Shiny colours
- **What the game does:** it has no shiny drawings. It turns the colours of the normal one around the colour wheel. Eighteen species have an angle of their own (`SHINY_COLOR_OFFSETS`); the others get one from their number, and a fusion from the halves that were shiny when it was fused.
- **Decision:** the app does the same as it loads a picture (`mon/shiny`), so every drawing, alternates included, has its shiny colours and the packs need no reconverting. The angles match the game's Ruby for all 501 species and every pair of them in all four states.
- **Halves:** `Pokemon::shiny` has a bit for each. Fusing sets them, unfusing gives each half its own back (before, the body always kept it), and DNA Reversers swap them. A fusion met already shiny gives it to one half at random when unfused, as in the game.
- **Saves:** the two bits were unused in the byte that holds `shiny`, so the format has no new version. A fusion saved before has neither, and gets the colours of one met already shiny.
- **Stars:** a gold star of our own on the HP box, the party and the summary, two if both halves are shiny. The game's "Shiny" animation plays as one comes out in battle.
- **Left out:** the game's black star for shininess that didn't come by chance (Shiny Balls).

## D-116 The day and night tint
- **Decision:** maps under the open sky take on the game's colours of the hour (`PBDayNight::HourlyTones`, blended by the minute), by the console's clock and what beds and the Sleeping Bag add to it. Darkrai's darkness has its own tone, on every outdoor map, as in the game.
- **How:** the map and the characters are drawn into a 512x256 picture in video memory, then onto the screen through the GPU's six colour stages, which do the game's sum on every pixel: grey by so much, add, take away (`app/tint_layer`). An overlay can't grey. By day nothing is in between and nothing is spent.
- **Memory:** 768 KB of video memory, which the 64 MB (D-108) don't include. If that can't be had, the map stays as it was.
- **Not tinted**, as in the game: fog, weather, pictures, messages and menus. A panorama behind a map is tinted here and isn't in the game.
- **The clock** is the console's, not the game's own of 24 minutes a day, as everywhere else in the port.

## D-117 Forgotten moves, sorting and tossing
- **Change moves** in the party (`pbRememberMoves`): a Pokémon keeps the moves it forgot (`mon::Pokemon::learned`, up to 32) and can take them up again anywhere, for free. The button only shows for a Pokémon with something to remember. The Move Relearner offers them too.
- **Fusions** remember what both halves knew. After unfusing, each half remembers everything the fusion knew, and is offered what it can learn itself.
- **Saves:** the list is behind bit 6 of the shiny byte, so older saves load as they are. Those Pokémon are given the moves they came with; what they forgot since then was never recorded. The empty section `LRND` marks a save that has the lists.
- **Bag:** Sort and Toss join Back, Give and Use. Sorting offers what the PC game offers for each pocket. Sorting the same way again turns the order round; on the PC any second sort does. Key items and machines can't be tossed.

## D-118 Trades are shown
- **Before:** the Pokémon changed places behind one line of text, and the item the player's Pokémon held was lost.
- **Decision:** `screens/trade` follows `PokemonTrade_Scene`: the player's Pokémon goes into its ball and up, the other trainer's ball drops in with three bounces and opens. Every trade uses it: the ones in towns, the Wonder Trades and Eusine's.
- **No scaling:** the Pokémon shrink and grow as a circle of their picture at 1x, as for a thrown ball (D-112). Battles and trades share that code (`draw_in_circle`, `draw_poke_ball`).
- The held item goes to the Bag. No Pokémon in the game's data evolves by trading, so there is no evolution afterwards.
- The first line names the original trainer only for the player's own Pokémon; the game doesn't keep other trainers' names.

## D-119 The quest log
- **Opening it:** the Quest Journal (`DEVONSCOPE`, from the quest man) and the Notebook open it from the Bag, as on the PC; Kanto has no Notebook. The START menu gets a ninth button, Quests, which works with one of them in the Bag, like Map with the Town Map.
- **The screen** (`screens/quest_log`): "Side Quests" and "Completed" on the bottom; the focused quest on the top, with its kind, place, description, and whoever gave it. The PC game's second page isn't needed.
- **Packs:** the record `QSTL` adds each quest's place and quest giver, and `PICT` gets those sheets (about 220 KB). With older packs the log works without both.
- Seven quest givers have no sheet in the game's folder; the PC game shows none there either.
- A quest with a running count in its description shows the text without the count.
- `kConverterVersion` is 36.

## D-120 Background sounds
- **What the game uses:** event commands 245 (play BGS) and 246 (fade it out), and map 142, whose own background sound starts on entering. Two sounds, "Flee" and "Door". 247 and 248 memorize and restore the music and the background sound together.
- **Playback** (`audio::Director`): one looping sound at a time beside the music, at the Sound volume. A map without one keeps what plays, as `Game_Map#autoplay` does. It pauses for a battle and stops at the title screen.
- **On the 3DS:** decoded whole like a sound effect (the longest is under 350 KB) and looped by the DSP on its own channel, so it adds no streaming work.
- **Packs:** sounds of category 4 and the record `ABGS`. Maps 783 and 784 name a "wind" that isn't in the game's folder and don't autoplay it, so nothing plays there, as on the PC.

## D-121 Difficulty, battle options and autosave
- **What the game does (6.9.5):** Easy and Hard are switches 665 and 666. Hard: every trainer Pokémon has 1.1 times its level (rounded up), trainers play at skill 100, and the level caps are 1.1 times higher (rounded down). Easy: the whole party gets EXP without the Exp. All, and poison doesn't hurt while walking. The description of Hard also promises healing items for trainers, but no script does that, so ours doesn't say it.
- **Where:** New Game asks for the difficulty after "Is this information correct?". Options has three pages while a game runs: General, Challenge (difficulty, level caps, battle style, no reviving, no heals in battle and outside) and Autosave. The launch screen's Options has only the first.
- **Saved with the game,** in the section `CHAL` and in the game's own switches and variables, not in `options.dat`: they are rules of one playthrough. The PC game keeps some of them in `$PokemonSystem`, which is in its save too. Older saves are Normal with every option off; older versions of the app skip the section.
- **"Will you switch your Pokémon?"** is on by default, as in the game: single trainer battles only, before the foe's next Pokémon; on Hard its name isn't given.
- **Poison while walking** was missing from the port altogether: 1 HP every fourth step, down to 1 HP, where it fades.
- **Different on purpose:** "No heals" and "No reviving" also stop Full Restore, Max Revive, Revival Herb and Sacred Ash, which the game's checks forget; with "No reviving", a lost battle that the story goes on from leaves one Pokémon with 1 HP, where the game can leave none.
- **Autosave** happens after healing at a Pokémon Center, after trainer battles or every x steps, and is off by default. It waits until the player could have opened the menu, so never inside an event; steps count from the last save.
- **Not here:** the "Battle type" option (all battles 2v2 or 3v3), and Remix, Expert, Randomized, Legendary and New Game+.
- **Packs:** nothing new; `kConverterVersion` stays 36.

## D-122 Remix and Expert Mode
- **What the game does (6.9.5):** Remix Mode (switch 974) reads `trainers_remix.dat` and `encounters_remix.dat`, Expert Mode (772) `trainers_expert.dat`. Nothing else changes. A map without Remix encounters keeps its usual ones.
- **Packs:** the records `TRNM`, `TRNX` and `ENCM` beside `TRNR` and `ENCT`, about 250 KB. The mode's Pokémon may name an ability, IVs, EVs and happiness, so they take 40 bytes instead of 20. Packs from before play as Classic. `kConverterVersion` is 37.
- **Trainers that a mode's table lacks** keep their Classic team. The PC game asks for a new trainer there.
- **Checked** against the game's own Ruby: every party of both tables and the walks of `make encounter-golden` with Remix on.
- **Gym types:** Remix leaders have other types than Classic ones (Brock is Steel). The game has a list for them, `GYM_TYPES_MODERN`, but picks it before the switch is on; here Remix Mode uses it, so signs and dialogue name the right type.
- **League rematch ranks** exist in Classic only, as in the game: also in Randomized Mode as long as trainers and gym types aren't randomized.

## D-123 The randomizer keeps seeds, not results
- **What the game does:** it shuffles the Pokédex, 4,000 trainer Pokémon, items and TMs once, which takes minutes on a PC, and keeps the results in the save.
- **Decision:** the save keeps five seeds (section `MODE`: wild, trainers, gym types, items, TMs). `world::Randomizer` works out what something turns into when it is asked, always the same for the same seed. "Reshuffle" is a new seed, so it takes no time.
- **The rules are the game's:** `getNewSpecies` (a stat total within the range, which widens when nothing fits), fuse everything, custom sprites only, legendaries only into legendaries unless allowed, egg groups for trainers, single-type gyms, the Champion's fully evolved team, items and TMs shuffled one to one, no key items, no free or Rare Candy shop stock. The dice differ, so a seed means nothing on the PC.
- **The settings are the game's own switches and variables**, so its events (the Help Man's reshuffle menus, gym signs) work on them. Because nothing is stored, a changed setting counts at once instead of after the next reshuffle.
- **Left out:** the References filter (needs a file list the packs don't have), "Single species" and the custom starter picker. Trainers always keep to their egg group, as `pbShuffleTrainers` does whatever the menu says.
- **"Custom sprites only"** looks fusions up in `mons.pak`: a few reads for each Pokémon, only while a team is made.

## D-124 Choosing the mode in New Game
- After "Is this information correct?" New Game asks for the mode, with the game's own descriptions on the top screen: Classic, Remix, Expert, Randomized, and Legendary once a save has won the League. Expert Mode sits in "Experimental options" on the PC; the game's mode menu already has its text.
- Randomized Mode opens its settings (`screens/randomizer`, also the Help Man's "Randomizer settings"): four pages of rows like Options.
- With another save there is a question about the starters' region, as in the intro. Not with random or legendary starters.
- The mode can't be changed later. The slot card and the Hall of Fame name it.

## D-125 Legendary Mode and New Game+
- **Legendary Mode:** every trainer Pokémon has a legendary half (in gyms the half with the gym's type stays), the starters are fused with legendaries, and the PC holds an egg of each of the 37 legendaries, which hatch in half the steps.
- Oak's balls show the starter's picture above the question, since a randomized or fused one is hard to tell by its name. The game shows it with a message of its own first.
- **New Game+** appears on the launch screen once a save won the League or beat Mt. Silver. As in the game, the new save gets that save's Pokémon (party and PC, at level 5 and the first stage of their line, with new moves) in the PC, its boxes' names and wallpapers, and its clothes and hats. The Bag doesn't come along; the old save stays as it is, because New Game+ needs a free slot.
- Pokémon in the Day Care and with Cerulean's officer come along too; the PC game leaves them behind.
- Every new game now gets its own Trainer ID and dice. Before, all had the same ID, and the first Pokémon the same IVs.

## D-127 People and Pokémon who walk with the player
- **Who:** the companions of the story, as in the game: Erika, Blue, the Rocket grunts, Eevee, Elekid and the others that `pbAddDependency2` names. Pokémon of the party don't follow; the game has no such thing.
- **How they walk** (`world/world_followers.cpp`): one step behind the player, jumping ledges after them. After a door they stand on the player's tile and step out of it, as in the game. A on one runs their common event.
- **What isn't possible with company,** with the game's own message: the bike, the Escape Rope, Dig, Fly and Teleport. There is no Surf prompt.
- **Saved** in the section `FOLW`. **Packs:** the record `FLWR` and the companions' sheets in `PICT`.

## D-128 Registered items and the ready menu
- **Registering:** items that do something on the map get a sixth button in the Bag, Register or Deselect. A small "SEL" marks them in the list.
- **SELECT** opens the ready menu, as the game's own key does: the party's field moves, then the registered items that are in the Bag, both by name. It opens with one entry too, as in the game. With nothing to show, a message says how to register.
- **Using one** goes through the party screen or the Bag, so every rule and message is the same as there, and the screen closes afterwards.
- With Debug tools on, SELECT counts when it is let go without another button, and the blocked-tile tint moved to SELECT+B.
- **Saved** in the section `REGI`.

## D-129 Pokémon hats
- **When:** once the event on map 357 has turned on switch 770, for every Pokémon but eggs and triple fusions. Hat is a button in the party and on the summary.
- **The screen** (`screens/hat`): choose one of the player's own hats, then move it. L mirrors it, R turns it over (which moves it, as in the game), X puts it back. Besides the D-pad, the pen can drag it. The hat's picture is 80 pixels and the sprite 96, so both stay at 1x and a step is 2 pixels: exactly half of the game's.
- **Where it shows:** wherever the whole picture is shown, battles included. Small icons go without, as in the game.
- **Different on purpose:** leaving the screen keeps the hat as it was; the game takes it off and still says that one was put on.
- **Cost:** no new textures. The battler cache draws the hat into the Pokémon's own.

## D-130 The Trainer Memo
- **Summary tab "Memo":** nature, the day and place the player got it, how (met, egg, traded, a fateful encounter), when and where it hatched, and its characteristic. In the party, an egg tells where it came from.
- **The date** is the console's clock without the hours added by sleeping, as `Time.now` is.
- Pokémon from older saves have no date, and those caught in the wild say "Faraway place", because the app didn't keep either. Everything caught from now on has both. Keeping the place also gives the small friendship bonus for levelling up where a Pokémon was caught.
- **The PC's group sort** has "Date caught" now that there is one.
- **Saved** with the hats in one section, `MEMO`, by the Pokémon's place, so the Pokémon records didn't change.

## D-131 The PC: item storage and wallpapers
- **A Pokémon Center's PC** asks "Which PC should be accessed?": Pokémon Storage, the player's PC, the Wallpaper Lottery (with a quest journal) and Log Off. The PC in the player's room is only their own. The Box Link still opens the boxes at once.
- **The player's PC:** withdraw, deposit and toss items. It starts with one Potion. The mailbox is always empty: no item in the Kanto game is mail.
- **Wallpapers:** the box's menu has "Wallpaper": sixteen from the start, 68 from the lottery, one Quest Point each. Points are the quests done less the wallpapers won, so nothing extra is saved.
- **How they fit:** the game's box is 162 x 148 at 1x, ours is larger, and pictures are never stretched. So the picture sits in the middle at 1x and goes on past its edges as in a mirror. The list shows the whole picture with its header.
- **The Porygon** that gets into the PC now and then is there: one time in 200, instead of on every 200th step.
- **Packs:** the wallpapers are in `wear.pak` as `wallpaper_<n>`. **Saved** in `PCIT` and `WALL`. **Memory:** two 256 x 256 textures (512 KB), made when a box is first opened.
- `kConverterVersion` is 37.

## D-132 Johto Touch, Kanto Classic and Unova Sleek
- **UI style** in Options now holds all four approved designs. Fusion Lab stays the default. The choice is in `options.dat` (style 0 to 3, still version 5), so it applies to the title screen and every save, and older files read the same.
- **How they are drawn:** like Fusion Lab (D-062): `ui::px` makes each piece on the console at 1x from the design kit's rules (`src/ui/pixel_styles.cpp`), and `tests/test_pixel.cpp` compares the pieces with the kit's own output by checksum. No new packs, so no new conversion: `kConverterVersion` stays 37.
- **What a style changes:** colours and pieces everywhere, and the layout where the design has its own. Johto Touch: round Start menu buttons and a large FIGHT button. Kanto Classic: a list Start menu with a help window, four plain battle commands, and the party with its first member large on the left. Unova Sleek: a dark 3 x 3 Start menu, the oval FIGHT button, and move details under the moves.
- **What stays the same:** every button does the same with the same keys, and no screen has more or fewer choices than in Fusion Lab.
- **Memory:** pieces share the 48-slot cache. Changing the style drops the old style's pieces, so two styles are never in memory together.
- **Tests:** every menu and a battle run in all four styles; the layout check fails on a button outside the screen, overlapping another or out of the D-pad's reach.
- Messages in battle now have the small "Tap to continue" hint of the other screens, not one button as large as the screen. A long ability description on the summary starts further left, to stay inside its frame.
