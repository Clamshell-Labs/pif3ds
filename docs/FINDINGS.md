# FINDINGS — Phase 0 source audit

Source audited: `github.com/infinitefusion/infinitefusion-e18`, branch `main` at
`064a09664aca2e83e28dff436fa37fff72236481` (committed 2025-01-22). Shallow clone, 3.8 GB, 20,059 files.
All paths below are relative to the repo root; `S/` = `Data/Scripts/`.
Analysis scripts: `tools/audit/` (Ruby 3.3, read-only, run against the clone).

Other upstream branches exist (`develop-6.6`, `6.6-prerelease`, `develop-e21`, …). `main` is the only one audited.
`S/001_Settings.rb:8` says `GAME_VERSION = '6.4.5'`, but `Data/VERSION` says `6.2.4`. The two disagree.

## 1. Hypotheses in the brief that turned out wrong

| Brief assumed | Actually | Evidence |
|---|---|---|
| RGSS1 / Ruby 1.8 runtime | **mkxp-z running Ruby 3.1**. `RGSS100J.dll` is there for compatibility only | `Game.exe` contains the string `mkxp-z`. Ships `x64-msvcrt-ruby310.dll` / `ruby300.dll` |
| Scripts live in `Scripts.rxdata` | `Scripts.rxdata` holds one stub, "Main", that loads the **plain `.rb` tree in `Data/Scripts/`** | Inflated stub: `load_scripts_from_folder(path)` |
| Essentials v18 + PBS text | **Essentials 19.1.dev**: GameData classes, data **compiled to Marshal `.dat`**. The repo has **no PBS folder** | `S/001_Settings.rb:3,635`; `Data/species.dat` etc. |
| "Local copy needed for assets" | The repo **already contains the full game**: Graphics 1.3 GB, Audio 545 MB, Data 160 MB, Windows exe | top-level listing |
| Gen 1 = dex 1–151 | True. Internal dex is 1..501 (`NB_POKEMON = 501`), and 1–151 match national order | `S/001_Settings.rb:24`; species.dat id_number 1=BULBASAUR … 151=MEW, 152=CHIKORITA, 252=AZURILL, 501=LUVDISC |
| Fusion sprites may be composited at runtime | **No compositing.** Every fusion sprite is a pre-drawn 96×96 cell in a spritesheet (community custom, or pre-rendered "autogen") | §4 |

None of these changes the decision to write a native runtime. The correction is about Ruby 3.1, not Ruby 1.8. A 3DS version would need mkxp-z (OpenGL, SDL2, PhysFS) plus MRI 3.1 plus 163 k lines of scripts, inside 124 MB on an 804 MHz ARM11. I found no 3DS port of mkxp or mkxp-z; the only RPG Maker player on 3DS is EasyRPG, which supports RM2000/2003 and not RMXP. The inline-Ruby problem in §6 is real, but it can be handled at export time (Ruby's own `Ripper` parser in the exporter), so the runtime does not need Ruby.

## 2. Script base inventory (`Data/Scripts/`)

425 `.rb` files, **163,545 lines**. Lines per top-level folder, largest first:

| Lines | Folder | In scope? |
|---:|---|---|
| 35,654 | 011_Battle (Move effects 10,489 · AI 4,431 · Battler 4,386 · Battle 4,220 · Scene 4,152 · Other types 2,786) | Partly: singles, in-scope move codes |
| 19,581 | 052_AddOns (IF features: double abilities, quests, wondertrade, HTTP, multisave…) | Small slices |
| 17,644 | 016_UI | Rewritten for two screens |
| 11,534 | 020_Debug | No |
| 8,028 | 007_Objects and windows | Replaced by native UI |
| 7,474 | 012_Overworld | Yes (movement, encounters, field moves: Cut) |
| 6,086 | 010_Data | Data model only, moved into the exporter |
| 4,715 | 004_Game classes | Yes (Game_Character, Game_Map, Interpreter) |
| 4,701 | 021_Compiler | No (the exporter reads `.dat` directly) |
| 4,642 | 018_Alternate battle modes | No |
| 4,285 | 048_Fusion | Yes |
| 4,156 | 014_Pokemon | Yes |
| 4,061 | 013_Items | Partly |
| 3,981 | 017_Minigames | No |
| 3,938 | 050_Outfits | No at runtime. The exporter pre-bakes default outfits (§7) |
| 3,312 / 3,308 | 001_Technical / 049_Compatibility | No |
| 3,008 | 005_Sprites | Partly |
| 2,473 / 2,218 | 003_Game processing / 025-Randomizer | Minimal / No |
| ≤1,825 each | Scenes, Trainers, Utilities, Save, Map renderer, Audio, Main | Partly |

## 3. Fusion rules (verified in code)

All of these are in `S/048_Fusion/FusedSpecies.rb` unless marked otherwise. Fusions are not stored in data. They are built when requested, from the symbol `B{body}H{head}`. See `S/010_Data/001_GameData.rb:36-48`.

- **Fusion ID / dex number**: `body_dex * NB_POKEMON + head_dex` (`:123-125`; `S/052_AddOns/FusionUtils.rb:271-276, 292-294`). Symbol `:B{body}H{head}`.
- **Base stats** (`:137-154`, `:374-376`): `fused = (2*dominant)/3 + other/3`, using integer division on each term separately.
  - Head-dominant: **HP, Sp.Atk, Sp.Def**.
  - Body-dominant: **Atk, Def, Speed**.
  - This confirms the brief's 2:1 guess. Note that `floor(2a/3) + floor(b/3)` can be 1 lower than `floor((2a+b)/3)`. The port must copy this exactly.
- **Types** (`:127-135`). Every species has `type2` set; a single-type species stores `type2 == type1`, e.g. PIKACHU ELECTRIC/ELECTRIC.
  - `type1 = head.type1`, except **if the head is NORMAL/FLYING, type1 = FLYING**.
  - `type2 = body.type2`, except **if body.type2 == type1, then type2 = body.type1**.
  - `Pokemon#types` (`S/014_Pokemon/001_Pokemon.rb:552-557`) drops a duplicate, so a fusion can end up single-typed.
- **Abilities** (`:191-199`): normal = `[body.abilities[0], head.abilities[0]]`. Hidden (`:214-236`) = `[body.ab[1]||ab[0], head.ab[1]||ab[0], body.hidden[0]||…, head.hidden[0]||…]`. The player picks an ability and a nature on the fusion screen (`S/048_Fusion/PokemonFusion.rb:989-1001, 1093-1125`).
- **Moves learnable**: `body.moves + head.moves`, concatenated and not deduplicated (`:170-180`). At fusion time the player chooses "combine", "keep body's" or "keep head's" (`PokemonFusion.rb:1035`).
- **Base EXP** = floor average. **Catch rate** = min of the two. **Happiness** = head's. **EVs** = floor average per stat (`:156-168, :336-338, :382-387`).
- **Growth rate**: the first of `[Fast, Medium, Parabolic, Fluctuating, Erratic, Slow]` that either part has (`:344-355`). **Gender**: always Genderless (`:357-359`, marked TODO upstream).
- **Evolution**: each half evolves on its own. The body's evolutions give `B{evo}H{head}` and the head's give `B{body}H{evo}`, with the same method and parameter (`:255-291`). If both halves can evolve, the player chooses (`001_Pokemon.rb:1233-1250`).
- **Fused level** (`PokemonFusion.rb:1067-1081`): DNA Splicers give `(2*max + min)/3`. Super Splicers give `max`. EXP of each half is stored for unfusing (`:874-875`; `S/052_AddOns/New Items effects.rb:1586+`).
- **Name**: prefix of the head + suffix of the body from `GameData::SPLIT_NAMES` (`S/048_Fusion/SplitNames.rb`). If the last letter of the prefix equals the first letter of the suffix, one copy is dropped (`:238-253`).
- **Splicer flow**: `ItemHandlers` for DNASPLICERS, SUPERSPLICERS and INFINITESPLICERS(2) → `pbDNASplicing` / `pbFuse` / `pbUnfuse` (`New Items effects.rb:601-640, 1459-1700`). Mons received in trades cannot be unfused.
- **Stat formula** is standard Gen 3+ (`001_Pokemon.rb:1363-1371`). `calc_stats` (`:1403`) has a "no levels mode" switch. That is out of scope.

## 4. Sprites

- **Back sprite = front sprite mirrored** (`S/011_Battle/005_Battle scene/004_PokeBattle_SceneElements.rb:626-628`). One image per mon.
- **Base (unfused) sprites**: `Graphics/CustomBattlers/spritesheets/spritesheets_base/{dex}.png`, 960×960, with alt letters listed in `Data/sprites/BASE_SPRITES` (5,513 entries).
- **Custom fusion sprites**: `Graphics/CustomBattlers/spritesheets/spritesheets_custom/{head}/{head}{alt}.png`. 1920×2496 = 20 cols × 26 rows of 96×96 cells. The cell index is the body id (`row = body/20, col = body%20`; `002_PIFSpriteExtracter.rb:1-2, 52-60`; `CustomSpriteExtracter.rb`). The index is `Data/sprites/CUSTOM_SPRITES`, 172,579 entries of the form `head.body[alt].png`.
- **Autogen sprites**: `Graphics/Battlers/spritesheets_autogen/{head}.png`. 960×4896 = 10 cols × 96 px, cell = body id (`AutogenExtracter.rb`). These are pre-rendered offline upstream; the game does no layering or palette work at runtime.
- In game, sprites are scaled ×3 to 288 px (`get_resize_scale`).
- Sheets can be **downloaded at runtime** from infinitefusion.net (`S/052_AddOns/HttpCalls.rb`, `S/DownloadedSettings.rb`). A user's local copy may therefore have newer sprites than the repo.
- **Gen1 × Gen1**: 22,801 fusions. 16,356 have a main custom sprite (+6,439 alts). The other 6,445 use autogen. Autogen sheets 1–151 = 206 MB PNG.
- Each 96×96 sprite has 11–50 colours (sampled from sheet 25). 8-bit indexed + deflate ≈ **~0.95 KB per sprite** → ~22 MB for all Gen1×Gen1 autogen. Custom sprites will be larger; estimate up to 2×.
- **Overworld art is 2× upscaled pixel art.** Share of 2×2 blocks that are uniform: Outdoor 99.65 %, Indoor 98.36 %, Outdoor2 97.47 %, Interior2 99.99 %, characters/windowskins 100 %, animated ocean autotile 80.65 %. Tilesets are 256 px wide × up to 43,808 px tall.

## 5. Data tables (`Data/*.dat`, Marshal, GameData objects)

| File | Size | Entries | Notes |
|---|---:|---:|---|
| species.dat | 407 KB | 1,064 keys (501 base + 31 special/triple fusions, keyed by both symbol and number) | full stats, moves, evolutions, sprite offsets |
| moves.dat | 128 KB | 1,360 keys (~680 moves) | **361 distinct function codes** |
| items.dat | 121 KB | 1,384 keys | |
| abilities.dat | 21 KB | 466 keys | |
| types.dat | 2 KB | 18 real types + QMARK(S) + 8 combined "triple-fusion" types | |
| trainers.dat | 86 KB | 1,371 | (+ trainers_expert / trainers_remix variants) |
| encounters.dat | 37 KB | 165 maps | (+ _randomized / _remix) |
| trainer_types, metadata, map_metadata, town_map | small | | |
| messages.dat | | | uses `OrderedHash`. Needs a stub. Translations only, can be skipped |
| evolutions.dat | | | not Marshal (bad format version). Evolutions are inside species.dat anyway |

`CommonEvents.rxdata`: 109 events. 6 are parallel/autorun (sliding, timer, nightmare effects, clothes UI).

## 6. Maps and events

808 maps (`MapInfos.rxdata`), 18 MB. Start map **295 "Intro"** at (9,8) (`System.rxdata`). 83 seamless map connections (`map_connections.dat`).

**In-scope map set (30 maps)**, found by following transfer commands and connections from the intro:
Intro chain 295→160/157→139→186 → Player's room 48 → House 43 → **Pallet 42**, Oak's Lab 77 → **Route 1** 78 → **Viridian** 79 (+81 Mart, 371 Center, 83/84 houses) → **Route 22** 171 (rival) → **Route 2** 86/90/92/222, gates 88/89 → **Viridian Forest** 491 → **Pewter** 380 (+91/93 houses, 392 Center, 381/385 Museum) → **Pewter Gym** 386.
(Maps 67–73 are other versions of the player's room that `letter2` picks between. They need checking.)

- 4 tilesets: 23 Outdoor, 25 Indoor, 30 Outdoor2, 34 Interior2. 11 autotile sheets in total.
- At most **456 unique static tiles per map** (Pewter), up to 2 autotiles. Raw tile data for all 30 maps: 167 KB.
- **576 events, 923 pages.**
- **Event command codes used** (count): 0, 355 script (1,356), 101/401 text (1,229/502), 509 move-route step (1,078), 111 if (523), 412 end-if (523), 106 wait (431), 209 set move route (310), 655 script cont. (302), 223 tone (285), 250 SE (232), 122 variables (213), 411 else (210), 121 switches (206), 123 self-switch (206), 201 transfer (153), 402 choice-when (145), 231 show picture (105), 408 comment cont. (103), 108 comment (101), 210 wait for move (70), 102 choices (69), 404 end choice (69), 208 transparency (48), 235 erase picture (41), 117 call common event (36), 207 show animation (36), 249 ME (28), 232 move picture (26), 203 set event location (24), 115 exit (21), 241 BGM (18), 113 break (14), 314 recover all (12), 202 set vehicle (12), 104 (10), 112 loop (10), 413 repeat (10), 224 flash (7), 204 scroll map (5), 221/222 transition (4/4), 103 number input (4), 116 erase event (4), 242 fade BGM (3), 233 rotate picture (2), 118/119 label (2), 251 stop SE (2), 248 (1), 125 gold (1), 403 cancel (1).
- **Move-route codes**: 0, 1–4 (move), 14 jump, 15 wait, 16–19 turn, 23–25, 27 switch, 35/36 walk-anim, 41 graphic, 42 opacity, 44 SE.
- **Inline Ruby is the biggest finding.** There are **1,846 script snippets** (355/655 commands plus "script" conditions in 111) across the 30 maps, with about 141 distinct call heads. The most common:
  - `pbCallBub` speech-bubble marker: 873
  - `pbGet`/`pbSet`: 83
  - `pbReceiveItem`/`pbItemBall`: 90
  - `pbChangePlayer`: 28
  - `pbSmashThisEvent`: 27
  - `pbSetEventTime`: 24
  - `pbTrainerBattle` (as a condition): 43
  - `pbCut`: 28
  - `pbAddPokemon*`, `pbWildBattle*`, `pbTrainerIntro/End`, `pbChoosePokemon`, `pbPokemonMart`, `pbPokeCenterPC`, `pbStartTrade`, `pbEnterNPCName`
  - Several **multi-line programs**: starter randomisation with `psuedoHash` loops, `GYM_TYPES_ARRAY` lookups, `proc {|poke| …}` filters.
- Dialogue: 65,250 characters. Escapes used: `\PN`, `\V[n]`, `\C[n]`, `\f[..]`, `\^`, `\r`, `\n`, `\wt[n]`, `\wu`, `\|`, `\v[n]`.
- Common events called from in-scope maps (22). They are dominated by new-game setup: game mode, difficulty, randomizer options, starter set selection, "first save", outfit, PokéMart (CE13), Oak hard mode, radio, mushroom ×8.
- **Encounters** (encounters.dat, by map) include non-Gen-1 species:
  - Route 1: Hoothoot, Mime Jr.
  - Route 2: Sentret, Hoothoot
  - Viridian Forest: Ledyba, Pichu
- **Trainers** referenced in scope: 22 battles (Lass Mimi, Rival Blue ×3 starters, …). Of their mons, **33 are fusions**, e.g. Brock: `B16H74` L9 and `B95H50` L12 (`trainers.dat`, `LEADER_Brock`).
- Everything in-scope content can produce comes to **64 base species**: 47 Gen 1 plus 17 others (Johto/Hoenn starters from the starter-set option, Sentret, Hoothoot, Ledyba, Spinarak, Ariados, Pichu, Mime Jr., Scolipede, Oricorio, Scraggy, Luvdisc). Those mons can learn **161 moves at level 20 or below, using 99 function codes**.

## 7. Player appearance

The player's overworld and battle sprites are **built from layers at runtime**: base (skin tone) + clothes + hair + hat, each hue-shifted, plus a ball (`S/050_Outfits/001_OutfitsMain/LayeredClothes.rb:130-240`). Character customisation is out of scope, so the exporter will pre-bake one boy and one girl default outfit.

## 8. Audio

| Dir | Files | Size | Formats |
|---|---:|---:|---|
| BGM | 146 | 421 MB | 115 mp3, 16 ogg, 15 wav |
| ME | 48 | 53 MB | mp3/ogg/wav |
| SE | 3,010 | 72 MB | mostly wav/ogg. Cries are `SE/NNNCry.wav` (437) |
| BGS | 6 | 0.4 MB | WAV |

In-scope BGM is 12 tracks, **~35 MB as source mp3/ogg** (Pewter alone is 9.6 MB). Battle BGM/ME come from metadata/trainer types and are extra. There are **no LOOPSTART tags** (sampled), so tracks loop from the start.

## 9. Hardware facts checked

- makerom RSF keys (verified in Project_CTR `makerom/src/exheader.c:318-341`, `rsf_settings.c:103-111`):
  - `SystemModeExt: Legacy | 124MB | 178MB`
  - `CpuSpeed: 268MHz | 804MHz`
  - `EnableL2Cache: true`
- 3dbrew NCCH exheader: New3DS system mode 1 = Prod (124 MB), 2 = Dev1 (178 MB).
- A `.3dsx` cannot set exheader flags. It gets whatever memory its host title has. Speed-up can still be turned on at runtime (`osSetSpeedupEnable`).

## 10. Addenda (M2)

- **Terrain tag 17 is registered twice** (`S/010_Data/001_Hardcoded data/011_TerrainTag.rb`): `StillWater` and later `FlowerRed`. `GameData::register` stores by number, so FlowerRed (no surf/fish flags) wins. The exporter does the same.
- **Autotile frames:** Essentials' own renderer (`S/006_Map renderer/001_TilemapRenderer.rb:22-24, 120-131`) uses every 96 px frame of an autotile, at 5/20 s per frame unless the filename ends in `[n]`. mkxp's built-in Tilemap would cap at 8 frames; the game does not use it. The ocean autotiles have 32 frames.
- **Tile 0** carries priority 5 in RMXP tilesets, which is why an empty upper layer does not make a tile passable (`Game_Map#playerPassable?` returns on the first priority-0 tile).
- **2× downscale loss on the first maps:** Pallet 11 tiles, Oak's Lab 6, Route 1 1, Viridian 23, Pewter 0, Pewter Gym 0 (exporter report).
- **Ledges** block plain movement in the M2 probe; the game jumps over them (Essentials `Game_Player` ledge handling). M3.

## 11. Addenda (M3)

- **Frame rate:** the game runs Essentials at 40 fps (`S/001_Technical/001_MKXP_Compatibility.rb`). Walking is 10 frames (250 ms) per tile, running 5 frames (125 ms), jumps at walking speed; a ledge jump covers 2 tiles with a 24 px (2×) peak (`Game_Character#jump`).
- **Input:** a tap turns the player; a direction held for more than 1/20 s walks (`Game_Player#update_command_new`). Running is the ACTION button held, blocked on `must_walk` terrain (`pbCanRun?`).
- **Ledges:** `pbLedge` jumps two tiles when the facing tile's terrain tag is a ledge and the tile can be entered; the landing tile only needs to be not fully blocked (direction 0). Route 1 has ledge tiles on rows 5, 11–17, 19 and 41.
- **Doors and mats:** house exits are player-touch events on the mat the player arrives on, so you leave by stepping off and back on (normal Essentials behaviour). Door events have no graphic, so they trigger on stepping onto them (`over_trigger?`).
- **Connections:** 83 in total. In scope: Pallet ↔ Route 1 ↔ Viridian ↔ Route 22 / Route 2, Route 2 ↔ 90 ↔ Pewter, houses 91 ↔ 93. Out-of-scope neighbours (40, 59, 490) are closed edges.
- **Warps:** in the default game state, 29 of the 30 in-scope maps have at least one fixed-target warp (map 186 only has a variable-target one); several point at maps outside the 30-map scope (e.g. Pallet's second house → map 76). Lab doors branch on late-game switches (badge count ≥ 16) before the normal warp.
- **Missing graphics:** events on Viridian and Pewter use `doors3`/`doors4`, which are not in `Graphics/Characters` of the upstream repo. The exporter reports them and draws nothing.
- **Player sprite layers:** overworld frames are 80×80 at 2× (4×4 per sheet). The hat is a single 80 px column copied into every pattern and raised 2 px on odd patterns (`generateClothedBitmapStatic`, `positionHat`, `duplicateHatForFrames` in `LayeredClothes.rb`).
- **Map names** contain message escapes (`\PN's House`); expanded since M4.

## 12. Addenda (M4)

- **Commands in scope:** the 30 exported maps plus the common events they call have 8,059 commands. 1,585 of 1,748 Script commands and script conditions translate (91%). The rest are mostly marts, trades, party selection, outfits/hats and late-game hashes (`build/packs/event_coverage.json` lists each with a sample).
- **Text:** messages are joined from 101 + 401 lines with a space (Essentials `pbMessage` behaviour), escapes `\PN`, `\v[n]`, `\c[n]`, `\n`, `\r`, `\b` are expanded; wait/sound/speed codes are dropped.
- **Waits:** RMXP wait counts are 1/20 s (`command_106` multiplies by `frame_rate / 20`), so the runtime waits count × 3 frames at 60 fps.
- **Script switches:** System.rxdata names switches `s:<ruby>` (e.g. `s:tsOff?("A")`) that Essentials evaluates on every read. They are compiled to expression blobs.
- **Rival name:** the opening sets the rival's name through `pbEnterNPCName` into a string variable; the stand-in returns the default name.

## 13. Addenda (M5)

- **Scope:** Gen 1 plus 25 species the maps use = 176 species; 680 moves, all abilities, 18+ types, 25 natures, 6 growth rates. data.pak grows to 1.25 MB.
- **Sprites:** 31,152 sprites for the 176 × 176 pairs plus base forms: 20,267 custom, 10,709 autogen, 176 base, 0 falling back to the head's base sprite. mons.pak is 29.7 MB (about 950 bytes per sprite, 8-bit indexed + zlib). Full export takes about 6 minutes with 4 workers; re-exports reuse `build/cache/mons/`.
- **Golden check:** every head × body pair matches the game's own Ruby for name, types, stats, EVs, base EXP, growth, catch rate, happiness, abilities, hidden abilities, learnset, evolutions, stats at levels 5/20/50 and the default movesets (`make golden`: 31,152 lines, 0 diffs).
- **Upstream quirks kept:** a Normal/Flying head gives Flying as the first type; `pbChooseAbility` passes ability objects as "hidden" flags, so the fusion screen always offers the hidden slots; base HP 1 (Shedinja-style) stays at 1 HP.
- **Emulator:** summary screen at 60 fps (worst frame 16.7 ms) on Azahar; tabs, move rows, L/R and swipes work by touch and buttons. Azahar's CPU% readout varies run to run (12–70% on the same overworld scene), so CPU cost needs hardware.

## 14. Addenda (M6)

- **Mechanics generation:** Infinite Fusion sets `MECHANICS_GENERATION = 5`, not 7 as Essentials 19.1 defaults to. So paralysis quarters Speed, confusion hits itself 50% of the time, burn deals 1/8, crits use the gen 6+ stage table (Essentials' `NEW_CRITICAL_HIT_RATE_MECHANICS` is on) at ×1.5, Keen Eye doesn't ignore evasion and Oblivious doesn't cure Taunt. Weather from abilities lasts until replaced.
- **Upstream's `rand`:** `001_Technical/002_RubyUtilities.rb` defines a top-level `rand` that calls `Kernel.rand`, and `Kernel.rand` draws with `oldRand` (`rand()` with no argument is `oldRand(2)`, an integer). Overriding `Kernel#rand` alone misses every call; the oracle replaces `Kernel.oldRand`.
- **Fusion species data draws random numbers:** `GameData::FusedSpecies#get_wild_item` calls `rand(2)` three times each time a fusion's species data is built, which happens many times per battle. In the game this only shifts the random sequence.
- **Golden result:** 2,000 random battles (seed 7): 1,929 match line for line and draw for draw, 71 skipped for Metronome, 0 differ. The default 300 (seed 1): 293 match, 7 skipped.
- **EXP, catching, running (M6b):** `--exp --catch` runs the oracle with EXP on (`pbGainExp` only) and, in wild battles, a random Bag of balls; the policy runs every 7th round and throws on every 3rd round or when the foe is at half HP. 2,000 battles (seed 11): 1,941 match, 59 skipped for Metronome, 0 differ; 367 catches across all 22 balls. Upstream quirks kept: EXP is given for a capture (`GAIN_EXP_FOR_CAPTURE`, gen 5); Infinite Fusion makes the *last* ball of a kind likelier to be a critical capture (`x*2/12` with fewer than 300 owned); the ball leaves the Bag when chosen, not when thrown. A move chosen this round and forgotten for a new one mid-round is still used (the choice holds the old move object).
- **Encounter golden:** `battle_golden.rb --encounters` walks 400 grass steps on each exported map with encounters, for six hours of the day and six lead abilities, through the game's `PokemonEncounters`; `make encounter-golden` replays them: 216 walks, about 8,700 encounters, 0 differ. The step count and the chance accumulator reset when a battle starts (`pbBattleAnimation`), not when an encounter is rolled; without that reset the encounter rate climbs to two in three steps.
- **Evolution quirks:** `Pokemon#species=` clears `@ability`, so an evolved Pokémon takes the new species' ability at the same index (a fusion's chosen ability is lost too). Evolution checks match in all 2,000 golden battles once evolutions into out-of-scope species count as none.
- **Wild fusions:** `pbBattleOnStepTaken` fuses two encounter rolls with chance 1 in `VAR_WILD_FUSION_RATE` (5 when unset) in classic mode.
- **Scope of the engine:** about 150 move function codes and 120 abilities: every code in the default movesets of in-scope species and fusions up to level 25, and every ability they can have except Imposter. Level-up moves learned later (and a few level-1 and evolution moves) still use about 110 codes that are not ported; `build/host/pif_battle_golden build/packs/data.pak --coverage` lists them with their learn levels. Not ported at all: held items (D-038), double battles, Mega/primal forms, Snatch, Magic Coat, Instruct, Imposter (Transform as a move works).
- **Trainer AI (M6c):** `battle_golden.rb --ai` keeps the game's own `PokeBattle_AI` for the foe (wild battles too) and gives trainer scenarios the types Lass (skill 16), Rival (36) and Gym Leader (100) in turn. 2,000 battles each at seeds 11 and 5: 1,941 and 1,953 match, 0 differ (Metronome skipped), including 14 AI switch-outs. `Trainer#skill_level` is 100 for every trainer when the game's hard-mode switch is on. AI quirks kept: `pbAIRandom(0)` draws a Float (an empty or all-zero choice list still consumes a draw); the damage-ability blacklists compare move ids with ability ids and never match; charging moves score 0 damage (`2/3` is integer 0); Mimic's "already known" check compares move objects with ids and never matches; a single-typed switch-in multiplies by 8 rather than 1.
- **Trainer parties:** in-scope trainers set at most species, level, moves and ability index, never items, IVs or EVs. The rival's party uses MEW as a stand-in for the player's rival starter (game variable 250); the rival's name comes from game variable 12 when it is a string. `make trainer-golden`: all 21 exported trainers match `pbLoadTrainer` (personal ids aside).
- **Brock is winnable:** Brock's v0 party is Geogey (Pidgey body, Geodude head, Lv 9: Gust, Sand Attack, Rock Tomb, Rock Polish) and Dignix (Onix body, Diglett head, Lv 12: Rock Tomb, Bind, Dig, Rage), at AI skill 100. Against it, with the player picking the move the AI itself rates best, 300 fights each: Squirtle 12 + Pidgey 9 + Rattata 8 wins 98%; Bulbasaur 12 with the same partners 51%; Charmander 12 with them 0%, Charmander 14 + Mankey 10 + Pidgey 10 82%. As in the game, a Charmander start needs more levels or a Fighting type.

- **Battle hookup (M6d):** in-scope maps call `pbTrainerBattle(type, name, endSpeech, double, version, canLose)` for 13 trainers (21 parties counting the rival's versions; `canLose` is true only for the rival in Oak's lab), `pbWildBattle` 4 times and `pbDoubleWildBattle` once (Viridian Forest Beedrill, D-046). `pbStartOver` uses `$PokemonGlobal.pokecenterMapId` (set by `pbSetPokemonCenter` at the nurse) or the metadata home, which is map 3, an old copy of the player's house that the game never enters; the port uses the new-game position in Pallet Town instead until a Pokémon Center has been visited. `Settings::STARTING_OVER_SWITCH` (switch 1) is set after a black-out, as upstream.
- **Prize money:** `pbGainMoney` pays max foe level × the trainer type's `base_money`; `pbLoseMoney` takes max own level × 8/16/24/36/48/64/80/100/120 by badge count. The TRNR record now carries `base_money` and the trainer's own lose text (D-044).
- **Emulator check (Azahar):** a Route 1 grass encounter opens the battle screen; FIGHT and the moves work by touch, the HP bar drains, the foe faints and EXP is shown, the map comes back; Y throws balls and a caught Rattata joins the party; Lass Mimi's trainer battle (talked to) is won and her event goes on to its after-battle line. Evolution, black-out and the Brock fight are covered by host tests only so far. Screenshots: `/mnt/project-files/3ds-port/m6d/`.
- **Catches and nicknames (M7):** IF's `pbRecordAndStoreCaughtPokemon` calls `promptCaughtPokemonAction`, never `PokeBattle_BattleCommon#pbStorePokemon`, so the game asks no nickname after a catch, and a party with room takes the catch without the "has been added to your party" line. Nicknames are asked only for gifts (`pbNicknameAndStore`), which in-scope maps reach through the starter script the exporter doesn't translate yet. The "Your team is full!" menu (Add to your party / Store to PC) is IF's own (`052_AddOns/GameplayUtils.rb`); "Add" sends the chosen member to the PC and puts the catch in its slot.
- **Text entry in scope:** the only name prompt the exported maps reach is on Route 1: an NPC's script calls `pbEnterNPCName` with "Rival's nickname?", up to 12 characters, suggesting "Blue", and keeps the answer in variable 12 (the rival's name). It now opens the keyboard. The player's own name comes from the intro map, which isn't exported, so New Game asks it directly (D-048).
- **Emulator check (M7, Azahar):** New Game → keyboard → Pallet Town with "Yo, <name>!"; the dock, party switch, bag descriptions, Potion use ("Kabusect's HP was restored by 2 points."), Save (game.sav + .bak written), restart → Continue restores the spot, the party order and the event switches; Route 1's rival-name prompt opens the keyboard and the script says "you and Blue"; a catch with six Pokémon shows "Your team is full!", and Add to your party → Hitmonder puts the Pidgey in its slot. 60 fps; opening the bag costs one 19–27 ms frame (text measuring).


## 15. Addenda (M8)
- **The house stairs (first hardware run):** the stairs in the player's house call common event 101 "warpToRoom_Stairs", which picks one of seven bedroom maps from game variables 99 (age, set by the intro, default 10) and 52 (gender, 1 = boy): boy 10–12 → 69, 13–15 → 67, 16–17 → 71; girl 10–12 → 68, 13–15 → 48, 16–17 → 70; anything else → 73. New Game left variable 99 at 0, so the stairs went to map 73, which wasn't exported. All seven are exported now and New Game sets the intro's values (D-051). Saves from M7 get the same values on Continue.
- **Opening sequence as written:** the intro (map 186) wakes the player in the bedroom at (8,9) in pajamas (`setupStartingOutfit`). Mom's autorun page sends a pajama-clad player back upstairs (a player move route right, then common event 101); the wardrobe (common event 80, `changeOutfit`) is the way out. The rival's nickname prompt comes from Mom on map 43, not from Route 1 as the M7 notes said. Going north out of Pallet sets switch 898; Oak's autorun (map 42 event 29) walks the player to the lab and keeps firing until switch 61, which the rival's lab battle sets.
- **Starter balls:** map 77 events 54–56 need switch 3 and the player facing up; the player stands below the counter, so the action button has to reach across counter tiles. `obtainStarter(i)` returns BULBASAUR, CHARMANDER, SQUIRTLE (randomizer and other-region switches aside); `setRivalStarter(1, 2)` stores the fused rival starter in variable 250 (body × 501 + head) and turns switch 840 on.
- **Trainer sight:** upstream decides "this trainer sees you" from the event's name (`Trainer(n)`), so the exporter now carries it (D-052). The rival in the lab is three events named `Trainer(5)`, one per starter position.
- **Emulator check (M8, Azahar):** New Game → bedroom → downstairs → "Oh, you're still in your pajamas" → back upstairs → wardrobe ("Red put on the Red outfit.") → downstairs → letter, Trainer Card, rival nickname keyboard → Pallet → north exit → Oak walks the player to the lab → Squirtle from the ball across the counter → the rival spots the player ("Not so fast, Red!") → battle against Charsaur won → leaving the lab no longer replays Oak's scene.
- **Poké Marts in scope:** Viridian's clerk (map 81 event 2) first hands over Oak's Parcel (and a free pair of DNA Splicers), and only sells after Oak gets the parcel (switch 988 "JourneyStarted"). Its shop and Pewter's both run common event 13, which picks the stock by badge count (`$Trainer.numbadges`). With no badges it sells Poké Ball, Potion and DNA Splicers; with one, DNA Reverser, Antidote, Parlyz Heal, Awakening, Burn Heal, Ice Heal, Escape Rope and Repel join. Pewter has no Mart building of its own: its door calls `enter_pokemart(:PEWTER)`, which moves the player to IF's shared Mart interior (map 357, door (12,12)); `exit_pokemart` brings them back to (43,24) in Pewter. Emulator check: the shared Mart's clerk sold 11 Poké Balls for $2,200, threw in a Premier Ball, and "Please come again!" followed on Quit.
- **Pokémon Center PCs:** the PC is a graphicless event on a walkable tile in front of the machine (map 392 (15,5), map 371 (15,4)): the player stands on it and presses A, which sets self switch A, and an autorun page runs `pbPokeCenterPC`. Emulator check: Pewter's PC opened the box screen, and picking up the only party Pokémon said "That's your last Pokémon!".
- **DNA Splicers:** Viridian's clerk hands over a pair along with Oak's Parcel, so fusing is available from the first town. `pbDNASplicing` checks the second Pokémon, `selectFusion` shows `FusionPreviewScreen`, and `pbFuse` runs `PokemonFusionScene`. The fusion's ability offer is the parts' hidden-slot abilities, as the M5 notes found. In `setFusionMoves`, what "Keep X's moveset" keeps also depends on which preview option was picked, and the port doesn't reproduce that: it keeps the moveset the label names (D-055). Upstream's `exp_gained_since_fused` is added inside the level-up loop, so a fusion that gains levels banks its gain once per level step. The port does the same, so unfused halves match upstream. Emulator check: Squirtle (Lv.6) + Bulbasaur (Lv.5) → Bulbatle Lv.5 (Rain Dish / Chlorophyll offered, moves combined), then unfused back to Squirtle Lv.6 and Bulbasaur Lv.5 at full HP.
- **Brock (map 386 event 3):** before the battle he runs `PokemonSelection.choose(1, 2, true, true)` ("you are only allowed to use as many Pokémon as the Gym Leader"), and after it `PokemonSelection.restore`, which also runs after a loss, once the player has blacked out home. Variable 152 is the current gym (the Pewter Gym door sets it to 1, and the gym's exits set it back to 0). The sign, Brock and the gym guide all name the type with the same `GYM_TYPES_ARRAY` script (D-056). Host run of the whole event: team choice → battle → Boulder Badge → TM39 → Wonder Trade ticket text, with the party back at 3. Emulator check: the team picker opened, the battle used only the two picked Pokémon, and after the loss and blackout the full party of three was back in Pallet.
- **Oak's Parcel (host run):** Viridian's clerk (map 81 event 2) sets switch 220 and gives the Parcel and DNA Splicers. Oak (map 77 event 7, page 7, standing at (11,13) by then) takes the Parcel, gives 5 Poké Balls and the Pokédex, and turns on switch 988 "JourneyStarted", which opens the Mart.
- **Item messages:** upstream's `pbReceiveItem` follows every item with "You put the X away in the Y Pocket.", and names a TM's move ("TM39 Rock Tomb"). The port shows only the first message, and a TM's number without the move name, because `ITMD` doesn't carry the move.

## 16. Addenda (M9)
- **Entering buildings:** door events run a move route (Through on, step into the door, Through off, graphic 208 = transparent) and then fade. For a few frames the player is drawn over the door tile, which matches upstream's own scripts; the door tiles are priority 0 and no door animation graphic exists in the game. Hardware reports of "the player overlaid on top when walking in" still need a screenshot to tell whether it is this or a real draw-order bug.
- **Screens opened by a button:** a screen pushed during the overworld update runs in the same frame's bottom-screen draw, so it sees the press that opened it. The START menu closes on START, so it must set `swallow_input_` like the Mart and keyboard do, or it opens and closes in one frame.
- **Audio:** the game folder mixes Ogg, MP3 and WAV, none with loop tags, so every track loops from its start. Brock's event sets `$PokemonGlobal.nextBattleBGM="kanto_gym_battle-BW"`; his trainer type's `battle_BGM` (`gymleader`) and Oak's lab BGM (`Lab`) aren't in the game folder. IF plays its victory "MEs" through `pbBGMPlay` with a `../../Audio/ME/` path, so they loop like music. `ndspInit` needs `sdmc:/3ds/dspfirm.cdc`.
- **CIA and ndsp:** a CIA's exheader must map the DSP's shared memory (`IORegisterMapping: 1ff00000-1ff7ffff`), or `ndspInit` faults writing it (data abort at 0x1FF57FFE, first seen on hardware with the M10 CIA). The 3dsx under the Homebrew Launcher and Azahar don't need it.

## 17. Addenda (doors)
- The door graphic `doors4` (and the other `doors*` sheets the Viridian and Pewter buildings name) is missing from the game folder. The door events still block the player in RMXP because passability tests `character_name != ""`, not the bitmap. The door page's route is: animate door, through on, move up, through off, opacity 0, close door, transfer.
