# FEASIBILITY — native New 3DS port, reduced scope

**Verdict: feasible.** Memory and storage are comfortable. The hard parts are behaviour, not hardware: the inline Ruby in events, and how much of the battle engine is needed. Facts and line references are in `FINDINGS.md`.

## 1. Screen and scaling policy

Overworld art is 2× upscaled pixel art: 97–100 % of 2×2 blocks are uniform (FINDINGS §4). The exporter **downsamples tiles, characters and windowskins by 2×**, which restores the native 16 px pixel art.

- **Top screen 400×240 at 1:1** shows 25×15 tiles of 16 px. The original shows 16×12 at 32 px, so we show a bit more map, in a GBA-like view. There is no cropping and no fractional scaling.
- **Battlers stay at native 96×96, 1:1.** That is 40 % of the top screen's height, close to the original's 288/384 = 75 % once the UI moves to the bottom screen. Back sprite = mirrored front, same as upstream.
- **Bottom screen 320×240**: menus, battle commands, dialogue choices, party/bag/summary, and the map name/minimap. The **dialogue box stays on the top screen** so the scene reads normally. Choices and number input go to the bottom.
- Lossy tiles: the exporter reports any 16 px tile whose 2×2 downsample is not exact. The fallback is a nearest-neighbour pick. There is no 32 px path in v1.

## 2. Size estimate (new code)

| Module | Est. LOC | Notes |
|---|---:|---|
| core (arenas, pack loader, input, timing, save, log) | 2,500 | |
| gfx (citro2d wrappers, tilemap + autotiles + priorities, sprite batcher, bitmap font, windowskin, fades/tone/flash, transitions) | 4,000 | |
| audio (ndsp, Opus streaming thread, SFX pool) | 1,200 | |
| world (map, passability/terrain tags, player, characters, move routes, warps, connections, encounters, Cut) | 4,500 | |
| events (≈55 command codes, ≈40 native script ops, message engine with escapes and bubbles) | 4,500 | |
| mon (species, fusion, stats, natures, learnsets, evolution, EXP) | 2,500 | |
| battle (state machine, damage, ~100 function codes, ~40 abilities, status, items, AI, EXP, catch) | 9,000 | largest |
| ui (title, start menu, party, summary, bag, mart, PC-lite, fusion screens, battle UI, save) | 7,000 | |
| platform/main | 800 | |
| tests (host) | 3,000 | |
| **exporter (Ruby)** | 4,000 | maps, atlases, events and script translation, data, sprites, audio |
| **Total** | **~43,000** | upstream Ruby for comparison: 163,545 |

## 3. Risks, ranked

1. **Inline Ruby in events.** There are 1,846 snippets in 30 maps, with about 141 call heads, including real programs (starter randomisation loops, gym-type tables, `proc` filters). *Mitigation:* the exporter parses each snippet with Ruby's own `Ripper` and maps known call patterns to native opcodes. Anything it does not recognise **fails the export** and is listed in a coverage report. A small table of hand-written native overrides, keyed by `(map, event, page, index)`, covers the leftovers. The M4 exit criterion is 100 % coverage.
2. **Battle breadth and fidelity.** 361 move function codes exist, and about 99 are reachable from in-scope learnsets (plus trainer movesets). IF adds double abilities and fusion-specific handlers. *Mitigation:* implement only reachable codes. Generate golden vectors by running the *original* Ruby formula methods (damage, catch, type mod, stats, fusion) under stubs on the host, and diff them in unit tests.
3. **Species scope does not match the content.** The early maps already use 17 non-Gen-1 species: encounters, Johto/Hoenn starter options, trade NPCs. **This is a product decision for you (separate card).**
4. **New-game setup sprawl.** The intro runs common events for game mode, difficulty, randomizer, starter sets, outfits and "download warning". *Proposal:* hard-wire classic mode, normal difficulty, no randomizer and Kanto starters. The exporter evaluates those branches with fixed switch values.
5. **Player outfit is composited and hue-shifted at runtime upstream.** The exporter pre-bakes one boy and one girl default. Customisation stays out of scope.
6. **Upstream drift.** `main` is 6.4.5 (Jan 2025), `develop-6.6` exists, and sprite sheets get downloaded at runtime. The exporter records the source version and hashes, and tolerates missing sheets by falling back to autogen and then base.
7. **3dsx memory.** A 3dsx cannot request 124 MB. The budget below fits in **64 MB** so the 3dsx (dev builds, 3dslink) works too. The CIA sets `SystemModeExt: 124MB`, `CpuSpeed: 804MHz` and `EnableL2Cache: true`. Whether this works on hardware is only verified on your device.
8. **Audio decode cost.** One Opus stereo stream on the ARM11 should be fine at 804 MHz, but it has to be measured. Fallback is OGG Vorbis (tremor) or a lower bitrate.
9. Minor: weather/fog/panorama, battle animations (`Animations.rxdata`, 26 MB of graphics), picture commands (105 uses of `show picture`, mostly intro and cutscenes). These get simplified effects.

## 4. Memory budget (target ≤ 64 MB app heap; 6 MB VRAM)

| Item | Where | Budget | Basis |
|---|---|---:|---|
| Code + static data | app | 3 MB | |
| Game data: species/moves/items/trainers/encounters, resident | heap | 1.5 MB | 407+128+121+86+37 KB source, flattened |
| Current map + up to 4 connected maps (tiles, passability, events, bytecode) | world arena | 4 MB | 30 maps = 167 KB tile data total |
| Dialogue strings (current map + common) | world arena | 0.5 MB | 65 K chars for all 30 maps |
| Tile atlases, 16 px, RGBA5551, 512×512 ×3 (current + 2 neighbours) | linear | 1.5 MB | max 456 tiles per map fits 1,024 slots |
| Autotile frames | linear | 0.5 MB | |
| Character sheets (16 px downsampled, 128×128 RGBA4444, 48 resident) | linear | 1.5 MB | |
| Fusion/battler sprite LRU (128×128 RGBA8 ×32 slots) | linear | 2 MB | 96×96 padded to power of 2 |
| Battle background + UI atlases + fonts | linear | 3 MB | |
| Tilemap layer caches (below/above player, 512×256 RGBA8 ×2) | VRAM | 1 MB | redraw only when scrolling crosses a tile |
| Framebuffers + depth (top 400×240, bottom 320×240, double-buffered) | VRAM | ~2 MB | |
| BGM stream: Opus decoder + 4×16 KB PCM ring | heap/linear | 0.5 MB | |
| SFX + cries cache (PCM16 mono 22 kHz) | linear | 4 MB | load on demand by map/battle |
| Scratch arena (decompression, per-scene) | heap | 8 MB | reset per scene |
| Save buffer | heap | 0.1 MB | |
| **Total** | | **~31 MB heap/linear, 3 MB VRAM** | leaves roughly 30 MB headroom inside 64 MB |

## 5. Asset pipeline and packs

**Exporter language: Ruby (3.x).**
- `Marshal.load` reads `.rxdata` and `.dat` natively. It only needs about 20 lines of class stubs, already prototyped in `tools/audit/mload.rb`, which loads all 808 maps in under 1 s.
- `Ripper` parses the inline Ruby snippets using the same grammar the game uses.
- Python would need a third-party Marshal reader and would have no faithful Ruby parser.
- Image work uses `chunky_png` (pure Ruby) or shells out to ImageMagick. Audio shells out to `ffmpeg` and `opusenc`.

**Where packs live:** `sdmc:/3ds/pif3ds/packs/*.pak`, read from the SD card and **not embedded in the 3dsx/CIA**. The binaries then contain only our code, so they can be shared without game assets. 3dslink pushes only code, which makes iteration fast. The exporter writes to a gitignored `build/packs/`.

**Common pack format** (spec in `docs/FORMATS.md` at M2): little-endian.
- Header: `magic 'PIFK'`, `u16 version`, `u16 kind`, `u32 count`, `u32 tocOffset`, `u32 crc32`.
- TOC entries: `u32 id`, `u32 offset`, `u32 size`, `u32 rawSize`, `u8 codec` (0 = none, 1 = LZ4).
- Records are 16-byte aligned so they can be DMA'd or used in place.

| Pack | Contents |
|---|---|
| `data.pak` | species, moves, items, abilities, types matrix, trainers, encounters, growth tables. Fixed-size structs, string table |
| `map_NNN.pak` | 3-layer u16 tile grid, passability/priority/terrain table, event table, compiled event bytecode, string table, connections |
| `tiles_TS.pak` | 16 px tiles in tex3ds-compatible format, per tileset, plus autotile frames. Per-map atlases are assembled at load from the map's used-tile list |
| `chars.pak` | character sheets (16 px), pre-baked player outfits |
| `mons.pak` | per fusion `(head, body)`: 96×96 8-bit indexed + palette, LZ4. Index is sorted by `(head << 16 \| body)` for binary search. Est. 22–45 MB for Gen1×Gen1 |
| `ui.pak` | windowskins, fonts (pre-rasterised bitmap font from the TTFs), battle UI, battlebacks |
| `audio/` | BGM as `.opus` (48 kHz, 64 kbps stereo, about 0.5 MB/min). SFX/cries as PCM16 mono 22.05 kHz in `sfx.pak` (DSP-ADPCM later if space matters) |

Fusion sprites are pre-baked by the exporter, in this priority order: custom main → autogen → base pair placeholder. There is no runtime compositing; the only runtime step is a palette → RGBA expand into the LRU cache.

## 6. Milestones and exit criteria

| # | Milestone | Exit criteria (all demonstrated) |
|---|---|---|
| 1 | Toolchain + hello world | `make` in the devkitPro docker image builds `.3dsx` + `.cia` (RSF with 124MB/804MHz/L2). Version string on both screens in Azahar. `make run` deploys by 3dslink. CI builds. Host test target builds and runs. |
| 2 | Exporter v0 + one map | `export.rb --game <path>` writes `data.pak`, Pallet `map_042.pak`, `tiles_23.pak`. Golden hash test. Map renders on top at 16 px with autotile animation. Bottom screen shows the minimap. D-pad scroll with collision. Lossy-tile report. |
| 3 | Player movement | Walk/run, 4-dir animation, priorities correct (pass under roofs/trees), warps and seamless connections Pallet ↔ Route 1 ↔ Viridian, steady 60 FPS with frame-time overlay. |
| 4 | Event interpreter v0 | All 30 maps exported. **Script coverage report at 100 %** (each snippet mapped to a native op or a listed override). Text/choices/switches/variables/self-switches/move routes/transfers/pictures. Intro → Oak's Lab plays through with the starter given. Host tests on interpreter traces. |
| 5 | Mon data + fusion | Fusion composition matches Ruby golden vectors for all 151×151 (stats, types, abilities, name, growth). Summary screen shows the fused sprite from `mons.pak` via the LRU. |
| 6 | Battle v0 → v1 | Wild battle (damage, type chart, accuracy, crit, PP, status), then trainers, AI, EXP/level-up/evolution prompt, catching. Damage and catch match golden vectors. The Brock fight (fusion mons) is winnable. |
| 7 | Menus, save, splicers | Party/bag/summary/mart/PC-lite. Save is versioned, CRC32, written temp-then-rename on SD, round-trip test. DNA/Super Splicer fuse and unfuse, matching upstream level/EXP rules. |
| 8 | Content pass | New game → Pewter badge with no softlocks, following a playtest checklist. Emulator run recorded. Hardware checklist handed to you. |

At each milestone I state what ran on the host, what ran in Azahar, and what has not been verified on hardware.

## 7. Decisions you need to make

1. ~~Species scope~~ **Decided 2026-12-19: Gen 1 (151) plus every species the in-scope content references (≈168 base, ≈28k fusions). Configurable list in the exporter.**
2. Approval to start M1, plus where the code repo should live.
