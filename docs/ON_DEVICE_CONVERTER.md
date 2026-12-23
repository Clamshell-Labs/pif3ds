# On-3DS converter plan

Status: **not offered to players** (D-109). This is the original design from 2026-12-21, kept because
the code in `src/convert` and `src/app/setup.cpp` refers to it. Companion doc: `docs/SELF_UPDATE.md`.

## 1. Goal

Ship the CIA with no game files, the way SV3DS does it for Stardew Valley:

1. The player installs `pif3ds.cia` (FBI QR code or FTP).
2. The player copies their own Infinite Fusion folder, or a single zip of it, to the SD card.
3. On first launch the app finds the files, checks the game version, converts them on the
   console with a progress bar, restarts itself and boots into the game.
4. Later launches go straight to the title screen. App updates arrive from inside the app
   (`SELF_UPDATE.md`) and reconvert only what changed.

No PC tools for the player, no bundled CIA in private project files, one public download.

## 2. Verdict: reuse, don't restart

The work so far splits into two parts, and only the smaller one is affected.

| Part | Size | Runs on | Verdict |
|---|---:|---|---|
| C++ runtime (`src/`: world, events, battle, mon, audio, UI, save) | ~22,500 lines | 3DS | **Keep as is.** It only reads packs and doesn't care who wrote them. |
| Pack formats (`docs/FORMATS.md`), save format | spec | both | **Keep.** The packs are the contract between converter and runtime. |
| Golden oracles (`tools/golden/`: fusion, battle, encounters, trainers) | Ruby | PC | **Keep.** They check the runtime against the game's own Ruby; unrelated to who converts. |
| Ruby exporter (`tools/exporter/`) | ~3,850 lines (+680 test) | PC | **Port to C++**, then use the frozen Ruby version as the reference for byte-for-byte tests. |
| `tools/skin/ui_pack.py` (font atlas, Pillow) | ~150 lines | PC | Port to C++ with `stb_truetype`. |
| ffmpeg audio transcode | — | PC | **Drop.** The runtime plays the game's own mp3/ogg/wav instead (§4.5). |

So roughly 85% of the code is reused unchanged. The port is about 4,000 lines of C++, mostly
straight translation of Ruby that already works and already has tests. The C++ converter is
one library built twice: for Linux (replaces `make export`, runs in CI) and for the 3DS
(the setup screen). After parity the Ruby exporter is retired so there is only one converter to
maintain.

Starting from the ground up would throw away a battle engine with 0 differences from the
game over 2,000 replayed battles, the event interpreter, the UI and the save system, to fix a
problem that lives entirely in the export step.

## 3. What SV3DS and forge.store do (and what we copy)

Researched from their READMEs and docs (`gonzalo-araoz/SV3DS-releases`, `EstebanPdN/forge.store`,
read 2026-12-21). SV3DS's source isn't public; only behaviour is documented.

**SV3DS conversion flow**
- The player copies the game's `Content` folder to `sdmc:/3ds/sdv3ds/Content`, or anywhere
  likely (SD root, `Stardew Valley/Content`). **A single `Content.zip` is read directly without
  unzipping**, because thousands of small files copy slowly to SD. *Copy this: test builds go over
  FTP, where 20,000 files is painful.*
- Missing or near-miss files get a specific message ("found a 1.5 copy", "Content inside
  Content", "unfinished copy"). *Copy this.*
- One setup screen with two choices (language, include sound), then A to start. Progress bar.
- **Sound converts in the background while playing**, with a small "Sounds N%" bar, resumable.
  *Same idea for our lazy sprites and audio indexing.*
- On failure it writes `setup_mem.log` to the SD card for bug reports. *Copy this.*
- The game files can be deleted afterwards. If kept, a future version that needs a new data
  format reconverts by itself. *Copy this.*
- It dumps the DSP firmware to `sdmc:/3ds/dspfirm.cdc` itself (as DSP1 does), so sound needs no
  extra step. *Copy this; it was a hardware stumbling block for us in M10.*
- It requires one exact game version (1.6) and refuses the old one.

**Updates and distribution (both projects)**
- A public GitHub repo whose releases hold the `.cia` and `.3dsx`. The stable URL
  `.../releases/latest/download/<name>.cia` backs a permanent FBI QR code.
- The app checks for a newer release at the title screen, in the background, never blocking.
  A prompt offers Update / Not now. The CIA installs over itself through AM and relaunches;
  saves and converted data are kept.
- forge.store details worth copying: a small `update.json` attached to every release (fallback
  when the GitHub API rate-limits), size **and** SHA-256 checked before install, the staged file
  goes to SD first, the install uses AM's overwrite transaction and never deletes the installed
  title, numeric versions that map onto the CIA title version, 20 s connect / 30 s total
  timeouts with 3 retries (their first short timeouts failed on slow Wi-Fi).
- forge.store also downloads optional resource packs, content-addressed by SHA-256. We don't
  need this: our data comes from the player's own files, never from us.

**Not copied:** SV3DS's "put your game's icon on the HOME banner" re-install trick (we already
have our icon and logo), multi-language setup, forge.store's catalog features.

## 4. Converter architecture

```
src/convert/            new: the converter library (C++17, no 3DS headers)
  vfs.{h,cpp}           game files from a folder or a zip (central directory + our inflate)
  marshal.{h,cpp}       Ruby Marshal 4.8 reader → a small tagged tree (port of rmxp.rb)
  rgss.{h,cpp}          RPG::Map, Event, Table, Tone, Color, MapInfo … views over that tree
  png.{h,cpp}           streaming PNG decode, row by row (port of png.rb, uses core/inflate)
  deflate.{h,cpp}       vendored miniz tdefl for writing zlib streams (mons.pak blobs)
  ruby_subset.{h,cpp}   recursive-descent parser for the Ruby subset the event scripts use
  data_export, map_export, tiles, chars, player_export, event_export, event_compiler,
  script_compiler, mon_export, sprite_export, title_export, audio_index, font_atlas
                        one-for-one ports of tools/exporter/lib/pif/*.rb
  pack_writer.{h,cpp}   writes FORMATS.md packs (the reader already exists in core/pack)
  job.{h,cpp}           step list, progress, cancel, resume stamps
tools/convert/main.cpp  host CLI: pif_convert GAME OUT [--maps …] (replaces make export)
src/screens/setup.cpp   3DS setup screen: find files, version, choices, progress, errors
```

Everything in `src/convert` builds and is tested on the host first; the 3DS build only adds
the setup screen. Host tests are cheap in tokens and time; emulator runs are not.

### 4.1 Reading the game files (vfs)

Search order: `sdmc:/3ds/pif3ds/game/`, `sdmc:/3ds/pif3ds/game.zip` (plus an optional
`graphics.zip` beside it, for copies over FAT32's 4 GB file limit), then the SD root for a
folder or zip containing `Data/MapInfos.rxdata`, any depth ≤ 2 (covers "Infinite Fusion/" inside
the zip). Only `Data/`, `Graphics/`, `Audio/` and `Fonts/` are read; the exe, `.git` and anything
else is ignored, so the player may copy the whole folder.

Zip support: stored and deflate entries, Zip64 records (the full game is ~2 GB, under FAT32's
4 GB limit). Reading a zip member is seek + our existing `core/inflate`. File names are matched
case-insensitively, as the game itself runs on Windows.

### 4.2 Marshal data (species, moves, items, trainers, maps)

A Marshal reader is small and well specified: nil/true/false, fixnum, bignum, float, string
(+ encoding ivar), symbol and symlink, object link, array, hash (+default), object with ivars,
`u` user-defined `_dump` (RGSS `Table`, `Color`, `Tone`), `e` extended, `C` user class, `S` struct.
The tree is an arena of tagged nodes; the export modules walk it the way the Ruby ones walk
Ruby objects. Biggest file is `species.dat` at 407 KB, trivial in memory.

Gotchas already learned in Ruby (FINDINGS, memory): names are ASCII-8BIT, force UTF-8;
`evolutions.dat` isn't Marshal; the game's GameData classes are keyed by both symbol and number.

### 4.3 Event scripts (the only hard part)

Today `script_compiler.rb` and `ruby_literal.rb` use Ruby's Ripper and accept a deliberately
small subset (calls listed in `natives.rb`, `$game_switches`/`$game_variables`, arithmetic,
comparisons, `&&`/`||`/`!`, `if/elsif/else`, string/number/symbol literals, constants like
`PBSpecies::X`). Anything else raises `Untranslatable` and lands in the coverage report.

On the 3DS there is no Ripper. Plan: a hand-written recursive-descent parser for exactly that
subset (~600 lines), producing the same tree shapes the Ruby compiler consumes. It doesn't need
to parse all of Ruby: when it meets anything outside the subset it reports Untranslatable, which
is what Ripper + the compiler do today. The parity test (§6) proves the two agree on every script
of the in-scope maps: same bytecode, same coverage list.

`ScriptCompiler::REWRITES` (hand rewrites of gym scripts, D-056) moves over as a table keyed by
the script text's hash. It is our code, not game data, so it can live in the app.

Rejected alternative: precomputing bytecode on a PC and shipping it in the CIA. That is derived
game content in the public download and would break on every game update.

### 4.4 Sprites, tiles and the lazy fusion cache

**Tiles, autotiles, characters, player layers, title/logo:** ported as is. Each source PNG is
small; decode, downsample/composite exactly as the Ruby does, write the map and data packs.

**Battlers.** Sheets are 1920×2496 (custom, 20×26 cells of 96 px) and 960×4896 (autogen).
`png.cpp` decodes **row by row**, so a sheet needs one 96-row band in memory (~740 KB RGBA),
not the 19 MB whole image, and decoding can stop once the needed row is reached.

- **Setup (eager):** base sprites for every species in scope, plus the fusions of the in-scope
  species, exactly what `mons.pak` holds today (31,152 sprites, ~30 MB). Matches the current
  runtime with no runtime change, so parity is testable byte for byte.
- **Later (lazy), when the species scope grows:** 576 × 576 pairs (6.9.5) would be ~400 MB and far too
  slow to make up front. Then `mons.pak` keeps only base sprites, and fusions go into
  `fusions/<head>.pak` cache files made on first use: a worker thread decodes the head's sheet
  and writes all its cells in one pass (one sheet ≈ 1–2 s on New 3DS, to be measured). The
  battle screen shows the head's base sprite as a stand-in until it's ready, and the overworld
  prefetches the heads in the current map's encounter table and the party. Credits (`MAUT`)
  carry over per sprite.

Infinite Fusion can download newer sprite sheets into the player's own copy at runtime, so a
player's folder may have newer sprites than the repo. The converter just uses what it finds.

### 4.5 Audio: play the originals, don't transcode

The game's audio is mostly mp3 (BGM 115 mp3 / 16 ogg / 15 wav; SE mostly wav/ogg; cries wav).
Encoding Vorbis on an ARM11 would take hours for 400 MB of BGM. Instead:

- The runtime gains decoders for what the game ships: **mp3** (vendored `minimp3`, CC0,
  header-only), **wav** PCM, and the existing Tremor for **ogg**. `wma` (rare) is reported as
  missing, as now.
- The converter builds `audio.pak` v2: the same `AIDX/AMAP/ATRN/ADEF` tables, plus a codec byte
  per entry, and `ADAT` holds the in-scope files **copied byte for byte**. Copying ~35 MB of
  in-scope BGM plus SE is a few seconds of SD writes. SV3DS-style background work isn't needed
  for this scope, but the job runner supports it.
- Risk: mp3 decode cost while the game runs (§8). The first milestone measures it.

### 4.6 Font atlas

`ui.pak` is drawn from the game's `Fonts/power green*.ttf` at 13 and 11 px without anti-aliasing.
Port `ui_pack.py` with vendored `stb_truetype` (public domain), thresholding coverage at the same
cut-off. Optional, as today: without it the pixel style uses the system font.

### 4.7 The job runner and resume

Conversion is a fixed list of steps (data, each map, player, title, font, base sprites, fusion
sprites by head, audio). Each output pack is written to `.tmp`, flushed, then renamed, and
recorded in `sdmc:/3ds/pif3ds/packs/convert.stamp` with the hash of its inputs and the converter
module version. Power loss or HOME → resume at the first step without a valid record. A later app
version that changes one module (say, the event compiler) reconverts only the packs it writes.

The 3DS runs the job on a worker thread on the app core while the setup screen draws progress,
the current step name and an estimate. New 3DS 804 MHz + L2 are already enabled by the exheader.
On failure: an error screen in plain words and `sdmc:/3ds/pif3ds/convert.log` with the step,
the file and the exception text.

After the last step the app **restarts itself** (`aptSetChainloaderToSelf` then exit; CIA only, D-063).
That releases every
converter allocation, so the game starts with a clean heap, as SV3DS does.

### 4.8 SD layout

```
sdmc:/3ds/pif3ds/
  game/  or  game.zip        the player's copy (any of the searched places works)
  packs/                     converter output (data.pak, map_NNN.pak, mons.pak, audio.pak, ui.pak)
  packs/convert.stamp        what was converted from what, for resume and reconversion
  fusions/                   lazy fusion cache (later)
  game.sav, game2.sav, …     saves (unchanged)
  convert.log                last conversion's log
sdmc:/3ds/dspfirm.cdc        dumped by the app if missing
```

Packs in RomFS (the old bundled CIA, D-050) stay supported for development only.

## 5. Checking the game version

Three questions, checked at every launch in under a second:

1. **Are the game files there, and which version are they?** Read `Data/VERSION` and the
   `GAME_VERSION = '…'` line of `Data/Scripts/001_Settings.rb` (the two disagree in the commit
   we audited: 6.2.4 vs 6.4.5, so show both). Compute a fingerprint: CRC-32 of `species.dat`,
   `MapInfos.rxdata` and the in-scope map files.
2. **Is that version known?** The app carries a small table of fingerprints it was tested
   with. Known → convert silently. Unknown → "This is Infinite Fusion X, which this version of
   the app hasn't been tested with. Convert anyway?" The converter is data-driven, so a newer
   game usually works; what doesn't translate shows in the coverage count on the done screen.
   A copy that is clearly not IF or is incomplete (no `MapInfos.rxdata`, missing sheets) gets
   a specific message, as SV3DS does.
3. **Do the converted packs match?** Compare `convert.stamp` (converter versions + game
   fingerprint) with the current app and files. Up to date → play. Stale and game files present
   → reconvert the stale packs. Stale and no game files → "This update needs your game files
   again" with where to put them; the old packs still play if the runtime can read them.

## 6. How we test it without burning tokens

- **Pack parity gate.** For each ported module, `make convert-parity GAME=…` runs the frozen
  Ruby exporter and the host C++ converter on the same game folder and compares the packs byte
  for byte (audio excepted: v2 differs by design). A module is done when its packs are identical.
  This needs no emulator, no screenshots and no hardware.
- **Unit tests** for marshal, zip, png and the Ruby-subset parser run in the existing
  `make test` / CI host job with tiny synthetic fixtures (no game data in the repo).
- **Emulator** only for the setup screen and the restart (Azahar, a few screenshots).
- **Hardware**, batched into one checklist per milestone: conversion time, the
  restart, sound, and later the self-update. Azahar doesn't enforce exheader rules (M10's
  `ndspInit` crash), so AM install and networking must be tried on the console.

## 7. Milestones, ordered by value

Sizes are relative to past milestones (S ≈ PR 20, M ≈ M7, L ≈ M6a).

| # | Milestone | Value | Size |
|---|---|---|---|
| C0 | **Re-baseline on the shipped game (6.9.5, §11.1).** Run today's exporter and all golden checks against the `releases` branch, fix what differs (576 species; `kDexIds` in `src/world/game_state.h` hardcodes 501). | Players have 6.9.5, not the 6.4.5 we built on; parity tests need the right reference | S–M |
| C1 | **Spike + foundations.** Marshal reader, zip/folder vfs, streaming PNG, miniz, pack writer, host CLI skeleton. Measure on Azahar and on hardware: decode one sprite sheet, decode one mp3 track while a map runs. | De-risks everything; numbers decide §4.4/§4.5 | M |
| C2 | **Data and maps on host.** data.pak, map packs incl. tiles, characters, player, title, events, the Ruby-subset parser and script compiler. Parity gate green. | Biggest chunk of the port, fully testable on PC | L |
| C3 | **Sprites, audio, font on host.** mons.pak (eager), audio.pak v2 + mp3/wav playback in the runtime, ui.pak. `make export` now runs the C++ converter; Ruby exporter frozen as the reference. | Host converter complete; one converter to maintain | M |
| C4 | **Setup on the 3DS.** File search incl. zip, version check, setup screen, progress, resume, log, DSP firmware dump, self-restart. Packs-free public CIA. | **The goal: the distribution model works** | M |
| C5 | **Self-update + release pipeline** (`SELF_UPDATE.md`). | Players stay current without a PC | M |
| C6 | **Every sprite offline (§11.2).** Lazy per-sheet cache from the player's own files, plus an optional background "convert all sprites" pass. | All ~420,000 sprites playable without internet | M |
| C7 | **Online sprite browser (§11.3).** Optional: fetch newer sheets from the game's sprite server, browse alts with credits, pick one. | Newest community sprites; needs C5's network stack and the IF team's OK | M |

C0 → C4 is the minimum for the new distribution model; C5 makes it last; C6 and C7 add sprites
on top. Each milestone depends on the one before, so they run one at a time, not in parallel.
New game content (Route 3, more maps) waits until C3, so features are written once, in C++.

## 8. Risks

| Risk | Likelihood | Mitigation |
|---|---|---|
| Ruby-subset parser disagrees with Ripper on some script | Medium | Parity gate over every in-scope script; disagreement shows as a byte diff, not a runtime bug |
| Marshal edge cases (links, user classes, Table layout, encodings) | Low | Port of a reader that already works; unit tests on synthetic dumps; parity gate |
| mp3 decoding too slow alongside the game on New 3DS | Medium | Measured in C1. Fallbacks: decode on the second core, or convert BGM to raw PCM/IMA-ADPCM at setup (bigger on SD, cheap to play) |
| Conversion too slow on the console (sheets) | Low–Medium | Streaming decode, measured in C1; setup converts only current content; lazy cache + background fill (C6) |
| The IF team objects to us using their sprite server | Medium | Ask before C7 ships; offline mode never depends on it |
| Game updates (IF ships often) change data or scripts | High over time | Version table + "convert anyway"; coverage count shown; fixes ship through self-update |
| Zip quirks (Zip64, unusual compressors, non-UTF-8 names) | Low | Support stored/deflate/Zip64; clear error naming the entry; folder copy always works |
| Hardware-only failures (AM install, network, exheader) | Medium | Batched hardware checklist per milestone; exheader checks in CI (`check_cia.py`) |
| Running out of tokens mid-port | Real | Order above: each milestone leaves a working state (Ruby export keeps working until C3) |

## 9. Using tokens well

1. **Port, don't redesign.** Translate module by module with the Ruby as the spec. No new
   features during the port.
2. **Byte-for-byte parity on the host is the main test.** It replaces most emulator screenshots
   and most debugging; a diff names the record that's wrong.
3. **One thread, in order.** The milestones depend on each other; parallel threads would
   re-derive the same context.
4. **Batch hardware tests** into one checklist per milestone instead of a back-and-forth.
5. **Freeze content work** (maps, UI polish) until C3 so nothing is written twice.
6. **Small PRs, merged on green**, each with a short DECISIONS entry instead of long docs.
7. **Cache the upstream clone setup**: sessions only need `Data/`, `Graphics/`, `Audio/`, `Fonts/`;
   a sparse checkout cuts the 3.8 GB clone and saves minutes per session.

## 10. Decisions (2026-12-20)

- **CIA only** for now (D-063). Releases ship no `.3dsx`; the restart and self-update paths only
  handle the installed CIA. The `.3dsx` still builds for development (`make all`).
- **The launch-screen logo is fetched from SteamGridDB** in the GitHub Actions release build, as
  `make logo-src` / `make logo-banner` do today, so the public CIA has it. Nothing is committed.

## 11. Which game source, and how many sprites (2026-12-20)

> **Decided 2026-12-22 (D-101):** every sprite is converted up front, on the PC and on the console,
> instead of the lazy cache of C6 and 11.2. There is no online mode (11.3, C7).

### 11.1 Base it on the shipped release, branch `releases` (6.9.5)

Checked on `github.com/infinitefusion/infinitefusion-e18`, 2026-12-21:

| Branch / tag | Version | Species (`NB_POKEMON`) | Custom sprites listed |
|---|---|---:|---:|
| `main` (what we audited and built on) | 6.4.5 (Jan 2025) | 501 | 172,579 |
| tags | newest tag 6.7 | | |
| **`releases`** | **6.9.5** (`LATEST_GAME_RELEASE = "6.9.5"`), includes the Hoenn side game | **576** | **236,516** |
| online index (`pif-downloadables/CUSTOM_SPRITES`, which the game downloads) | live | 576 | 242,222 |

`main` is almost two years stale. `releases` carries the current version number and matches the
game's own "latest release" setting, so it is the best stand-in for what players actually have.
Recommendation: **pin a `releases` commit as the reference** for parity tests, the known-version
table (§5) and the goldens. Re-baselining (C0) comes first, because the C++ port is checked against
the Ruby exporter's output and that output has to be right for 6.9.5. The fusion number rule is
unchanged (`body * NB_POKEMON + head`). The exporter already reads `NB_POKEMON` from the scripts;
the runtime has one hardcoded 501. The converter stays version-tolerant: it reads whatever copy the
player has, and the Hoenn side game's maps are simply not in scope.

### 11.2 As many sprites as possible, offline

What a 6.9.5 copy holds: 180,683 main custom fusion sprites and 55,828 alts in 3,429 custom sheets,
about 151,000 autogenerated sprites for the remaining pairs (576 autogen sheets), and 10,100 base and
alt base sprites. All of it is in the player's own folder, so **all of it can be offline**.

| | Sprites | Converted on SD (~1 KB each, today's format) |
|---|---:|---:|
| Current scope (Gen 1 + early maps) | 31,000 | ~30 MB |
| Every main custom fusion | 181,000 | ~190 MB |
| + every alt | 56,000 | ~60 MB |
| + autogen for the rest | 151,000 | ~145 MB |
| + base sprites | 10,000 | ~10 MB |
| **Everything** | **~420,000** | **~400–450 MB** |

SD space is fine. **Time is the problem**: about 4,600 sheets, at an estimated 1–2 s each on New 3DS
(to be measured in C1), is 1.5–2.5 hours. So:

1. **Setup converts only what the current content uses** (minutes, as planned).
2. **Lazy cache:** any other fusion is made from the player's own sheet the first time it appears.
   One sheet holds every body for one head and alt letter, so a single 1–2 s decode caches hundreds
   of sprites. Encounter tables and the party are prefetched on map entry, and the head's base sprite
   stands in for the second or two until it is ready.
3. **Optional "convert all sprites"** in Options runs in the background while playing or charging,
   resumable, SV3DS-style. When it finishes, the game's sprite folders can be deleted from the SD.

This needs the player to copy `Graphics/CustomBattlers` and `Graphics/Battlers` (the bulk of the game
folder). Keep the zip copy option, but note that FAT32 can't hold a file over 4 GB. If a full zip is
bigger, the setup message says to copy the folder instead, or to zip `Graphics` separately.

### 11.3 Online mode: yes, as an extra layer

The game itself already does this: it downloads the sprite index from
`raw.githubusercontent.com/infinitefusion/pif-downloadables` and whole sheets from
`infinitefusion.net/customsprites/spritesheets/…`, and limits itself to 15 sheet requests a minute.
A 3DS can do the same over HTTPS with the curl + mbedTLS stack from C5.

What it would look like: a **"Sprite options"** page from the summary or fusion screen. It lists every
sprite the online index has for that fusion (main and alts) with each artist's name, downloads the
sheet when you open it, shows the choices on the 1x grid, and saves your pick for that Pokémon. Any
sheet it downloads goes into the same cache, so it works offline afterwards.

The fallback order is: picked or online sprite already cached → offline cache → the player's own
sheet → autogen → the head's base sprite. The game never waits on the network.

Limits:
- 3DS Wi-Fi is 802.11b/g and slow in practice: count on a few hundred KB/s at best. A sheet is about
  1 MB, so a few seconds to view one head's sprites. That's fine for browsing one Pokémon but no good
  for bulk downloads, which the offline sheets cover anyway.
- The online index has about 5,700 sprites more than a fresh 6.9.5 copy. That is the real gain
  of online mode: sprites from the monthly releases since the player's copy.
- Respect the game's own limits: 15 sheet requests a minute, cache forever, a generic user agent,
  never prefetch in bulk.

Licensing and credit:
- The sprites are the community artists' work, contributed to Infinite Fusion. We never host or
  bundle them. The console downloads them straight from the game's own server, as the PC game does.
- Every sprite shows "Sprite by <artist>" (already done offline, D-060). Online mode also refreshes the
  credits file from the game's server so new sprites get their names.
- Using infinitefusion.net from a third-party app is the IF team's call, since it's their server and
  bandwidth. **Before C7 ships publicly, ask the IF team (Discord) for their OK.** If they decline,
  C7 is dropped and offline mode (C6) still covers everything in the player's copy.

### 11.4 Recommendation

Base the converter on the `releases` branch (6.9.5), re-baselined in C0. Make every sprite in the
player's copy playable offline through the lazy cache, with an optional background "convert all"
(C6). Add online browsing afterwards (C7), as an extra layer that never blocks play, and only once the
IF team agrees to us using their server.
