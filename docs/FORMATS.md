# FORMATS

All multi-byte values are little-endian. Writer: `tools/exporter/lib/pif/pack_writer.rb`.
Reader: `src/core/pack.{h,cpp}`. Any change here bumps the pack `version` and the
exporter golden hash (`tools/exporter/test/test_exporter.rb`).

## Pack container (version 1)

| Offset | Type | Field |
|---:|---|---|
| 0 | char[4] | magic `PIFK` |
| 4 | u16 | version (1) |
| 6 | u16 | kind: 1 = data, 2 = map, 3 = mons (sprites), 4 = audio, 5 = ui, 6 = wear, 7 = dex, 8 = battle |
| 8 | u32 | record count |
| 12 | u32 | TOC offset (32) |
| 16 | u32 | CRC-32 (zlib) of bytes `[32, size)` |
| 20 | u32 | total file size |
| 24 | u32[2] | reserved (0) |

TOC: `count` entries of 16 bytes: `char[4] fourcc, u32 offset, u32 size, u32 flags` (flags 0 = raw;
compression codecs arrive later). Record payloads start 16-byte aligned. The reader rejects bad
magic/version/kind, size mismatch, out-of-range TOC entries and CRC mismatch.

### Compressed packs

The converter writes map packs whole as one zlib stream: `PIFZ`, `u32 plain size, u32 zlib size,
u32 CRC` (the plain pack's CRC field, which is 0 inside the stream), then the stream. The runtime
reads both forms (`platform::read_pack_file`); the Ruby exporter writes plain packs.

## data.pak (kind 1)

| Record | Layout |
|---|---|
| `CHDR`, `CHTX` | Character atlas (see below) with the baked player sheets, in this order: 0 boy walk, 1 boy run, 2 girl walk, 3 girl run, 4 boy bike, 5 boy surf, 6 girl bike, 7 girl surf, 8 the surfboard, 9 to 22 what a surfing Pokémon looks like, one per body shape (8 + the `SPEC` shape). Each player sheet is Infinite Fusion's default outfit (base + clothes + hair + hat, `LayeredClothes.rb` `generateClothedBitmapStatic`) composited by the exporter. |
| `TERR` | `u32[64]` terrain-tag property bits indexed by terrain tag number. Bits: 0 ledge, 1 shows_grass_rustle, 2 land_wild_encounters, 3 double_wild_encounters, 4 can_surf, 5 can_fish, 6 can_dive, 7 waterfall, 8 waterfall_crest, 9 deep_bush, 10 must_walk, 11 ice, 12 ignore_passability, 13 bridge, 14 waterCurrent, 15 shows_reflections. Source: the game's `GameData::TerrainTag.register` calls (later registrations of the same number win). |

| `CEVT` | Common events: `u16 count` (highest exported id + 1), `u16 reserved`, then per id 12 bytes: `u32 blob offset` (from the record start), `u16 blob length` (0 = not exported), `u8 trigger` (0 none, 1 autorun, 2 parallel), `u8 reserved`, `u16 condition switch`, `u16 reserved`. Then the blobs (same format as `ESCR` blobs). Only common events the exported maps call, directly or through other common events. |
| `SSWS` | Script switches (switch names starting `s:` in System.rxdata): `u16 count, u16 reserved`, then `count` × 12: `u16 switch id, u16 reserved, u32 blob offset, u16 length, u16 reserved`; then expression blobs that leave one value. Evaluated with the asking event as context. |
| `NATV` | Native names the bytecode `CALL`s use, in id order: `u16 count`, then `count` NUL-terminated names. The runtime binds them by name to `src/world/natives.inc`; unknown names are reported and return nil. |
| `ITMN` | Items: `u16 count, u16 reserved`, then `count` × 16: `u32 symbol hash, u32 name offset, u32 plural offset, u16 id_number, u8 pocket, u8 reserved`, sorted by hash; then the strings. |
| `ITMD` | Item details in `ITMN` order: `u16 count, u16 0`, then `count` × 12: `u32 description offset, u32 price, u8 field_use, u8 battle_use, u8 type, u8 0`, then the descriptions. Optional (older packs: no descriptions, price 0). |
| `QUST` | Quests from `Quests.rb` and `TRQuests.rb`, sorted by id hash: `u16 count, u16 0`, then `count` × 16: `u32 id hash, u32 name offset, u32 description offset, u8 kind` (0 hotel, 1 field, 2 legendary, 3 Team Rocket, 4 main), `u8 0 × 3`; then the strings. |
| `QSTL` | What the quest log adds, in `QUST`'s order: `u16 count, u16 0`, then `count` × 12: `u32 place offset, u32 PICT name hash` (`quest/<sheet>`, 0 = none), `u8 frame width, u8 frame height` (at half size, 4 × 4 frames), `u16 0`; then the places. |
| `FLWR` | The events that can walk with the player (D-127): `u16 count, u16 0`, then `count` × 12: `u16 map, u16 event, u32 PICT name hash` (`walk/<sheet>`), `u8 frame width, u8 frame height, u16 0`, in our pixels. |
| `LRNM` | Who can be taught what: `u16 rows, u16 species, u16 machines, u16 0`; per TM/HM (sorted by item hash) `u32 item hash, u16 row, u16 0`; per row (a move, in `MOVE` order) `u16 MOVE index, u16 0` and one bit per `SPEC` entry, padded to 4 bytes. A bit is set if the species has the move as a tutor, egg or level-up move. |
| `GART` | The Game Corner's images (D-075), halved from the game's: `u16 count, u16 0`, then per image `u32 offset, u16 width, u16 height`, in the order of `ui::Art` (`src/ui/painter.h`). At the offset: `u16 colours, u16 0`, the palette as RGBA8, then `width × height` palette indices, padded to 4. Left out when an image is missing. |
| `WTHR` | The weather's particles and the sandstorm's tile (D-090), laid out like `GART`, in the order of `world::WeatherArt` (`src/world/weather.h`). Left out when a picture is missing. |
| `PICT` | The pictures events show (D-094), as the game's own PNG and JPEG files: `u16 count`, `u16 0`, per picture `{u32 symbol hash of the name, u32 offset, u32 size}`, then the files, padded to 4. Fogs and panoramas (D-095) are named `Fogs/<file>`, `Panoramas/<file>` and the sheets of `ANIM` `Animations/<file>`. The town map's (D-102) are `map/map`, `map/map_postgame`, `map/location_icon`, `map/mapFly` and `mapCursor`. The balls thrown in battle (D-112) are `<ITEM>/thrown` (eight pictures side by side) and `<ITEM>/open`. |
| `ANIM` | The map's small animations (D-096): `u16 count`, `u16 0`, `u32 offset` per id (0 = none). Each: `u32` symbol hash of its picture (`Animations/<file>`), `i16 hue`, `u8 position` (over a character: 0 top, 1 middle, 2 bottom), `u8` frames a second, `u8 frames`, `u8 sounds`, `u16 0`; per sound `{u8 frame, u8 volume, u8 pitch, u8 0, u32 AIDX key}`; `u16` first cell of each frame and the end, padded to 4; per cell `{u8 pattern, u8 opacity, u8 blend, u8 mirror, i16 x, i16 y, i16 zoom, i16 angle}`, in the game's pixels. |
| `CARD` | The Trainer Card backgrounds (D-098), in the printer's order: `u16 count`, `u16 0`, per card `{u32 symbol hash of its picture (`Trainer Card/backgrounds/<id>` in `PICT`), u32 city hash or 0, u16 switch (0 = always, 0xFFFF = only the art gallery sells it), u16 0, u32 name offset}`, then the NUL-terminated names. |
| `WEAR` | What the player can wear (D-099): `u16 hats, hairstyles, clothes, tags`, then per item in that order `{u32 symbol hash of its id, u32 id offset, u32 name offset, u32 description offset, u32 price, u16 first tag, u8 tag count, u8 looks}` (looks: a hairstyle's colours, else 1 if it has an overworld picture), then the tags (`u32` symbol hash of the tag in capitals; also store and region tags, and `POKEMON-<species>`), then the NUL-terminated strings. |
| `TMAP` | The town map (D-102), from `Data/town_map.dat`: `u16 places, u16 maps`; per place, in the game's order, 16 bytes `{u8 x, u8 y` (squares of 8 pixels at half size)`, u16 map` (0 = Fly can't land here)`, u16 x, u16 y` (where on that map)`, u32 name offset, u32 point of interest offset}`; per map, by id, `{u16 map, u8 x, u8 y}`, the square it lies on; then the NUL-terminated strings. A map without a square, such as most buildings, has no entry: the player's marker stays where it was. |
| `MNAM` | Every map's name: `u16 count`, `u16 0`, per map `{u16 id, u16 0, u32 offset}` by id, then the NUL-terminated names. |
| `LOGO` | The launch screen logo (D-061): `u16 width, u16 height`, then `width × height` RGBA8 texels (bytes R, G, B, A), rows top to bottom. The exporter trims the transparent border of `--logo` (default: the game's `Graphics/Titles/pokelogo.png`) and area-averages it to fit 240 × 160, so the console draws it at 1x. Optional. |
| `CRED` | The game's credits text (D-061): `Scene_Credits::CREDIT` from the user's game scripts, UTF-8, lines separated by `\n`, `{SPRITER_CREDITS}` replaced by the top 100 artists of `Sprite_Credits.csv (Sprite Credits.csv before 6.9)` two per line, plugin credits removed. `<s>` splits a line into two centred halves. Optional. |
| `SPEC` | Species in scope (D-027): `u16 count, u16 NB_POKEMON`, then `count` × 84 sorted by id (three-way fusions, 999999 and up in the game, are numbered from 60000, D-078): `u16 id, u16 nat_dex, u32 symbol hash, u32 name/prefix/suffix string offsets` (prefix/suffix = `SPLIT_NAMES` fusion name parts), `u8 type1, type2` (TYPE indices), `u8 base[6], evs[6]` (HP, Atk, Def, Spe, SpA, SpD), `u16 base_exp`, `u8 growth` (GROW index), `u8 gender_kind` (0 ratio, 1 always male, 2 always female, 3 genderless), `u8 female_chance` (of 256), `u8 catch_rate, happiness, flags` (bit0 always use the generated sprite), `u16 abilities[2], hidden[2]` (ABIL indices, 0xFFFF none), `u16 height, weight`, `s8 back_x, back_y, front_x, front_y, altitude, shadow_x`, `u8 shadow_size, u8 shape` (1 to 14, 0 unknown), `u16 pad`, `u32 moves offset, u32 evolutions offset`, `u32 wild items[3]` (symbol hashes of what a wild one may hold: common, uncommon, rare; 0 none). Then strings (padded to 4), then the lists: moves `u16 n, u16 0, n × (u8 level, u8 0, u16 MOVE index)`; evolutions `u16 n, u16 0, n × (u16 target id, u16 0, u32 method hash, s32 parameter)`. Evolutions to species outside the scope are dropped (listed in the export report). |
| `MOVE` | All moves: `u16 count, u16 0`, `count` × 28: `u32 hash, u32 name/description/function-code string offsets, u8 type, category (0 physical, 1 special, 2 status), power, accuracy, pp, effect_chance, s8 priority, u8 target` (index in `017_Target` registration order), `u32 flags` (bit n = flag letter `a`+n). Then strings. |
| `ABIL` | `u16 count, u16 0`, `count` × 12: `u32 hash, name offset, description offset`. Then strings. |
| `TYPE` | `u16 count, u16 0`, `count` × 12: `u32 hash, u32 name offset, u8 flags` (bit0 special, bit1 pseudo-type), `u8 pad[3]`; then `count × count` u8 effectiveness `[attacker][defender]`: 0 immune, 1 not very effective, 2 normal, 4 super effective. Then strings. |
| `NATR` | `u16 count, u16 0`, `count` × 12: `u32 hash, u32 name offset, u8 raised stat, u8 lowered stat` (stat index + 1; 0 none), `u16 0`. Then strings. |
| `GROW` | Growth rates: `u16 count, u16 max_level`, then per rate `u32 hash, u32 exp[max_level + 1]` (minimum total EXP for each level). |
| `ENCT` | Wild encounters of the exported maps (classic mode, version 0): `u16 map count, u16 0`, then per map `u16 map id, u16 table count, u32 offset` (from the record start), sorted by map id. At the offset, per table `u8 type, u8 step chance, u8 entry count, u8 0` and `entry count` × 6: `u16 species id, u8 chance, u8 min level, u8 max level, u8 0`. Types: 0 Land, 1–5 Land Day/Night/Morning/Afternoon/Evening, 6–8 Land1–3, 9–14 Cave (same variants), 15–20 Water (same variants), 21 OldRod, 22 GoodRod, 23 SuperRod, 24 RockSmash. Entries are sorted by chance, highest first, with the game's own sort (as `choose_wild_pokemon` sorts them). Species outside the scope are dropped. |
| `TRNR` | Trainers the exported maps battle or register as partners (classic mode): `u16 count, u16 0`, then per trainer (sorted by type hash, name, version) 32 bytes: `u32 type symbol hash, u32 name offset, u32 type name offset, u16 version, u8 skill level, u8 type gender (0 male, 1 female, 2 mixed), u16 type id_number, u8 party size, u8 item count, u32 party offset, u32 lose text offset, u16 type base money, u16 0`. At the party offset, per Pokémon 20 bytes: `u32 species id` (a fusion id, or `0x80000000 | variable` for a placeholder species: 250 = the rival's starter, 1–3 = game variables), `u8 level, u8 ability index, u8 gender, u8 nature` (0xFF = not set), `u16 moves[4]` (0xFFFF = none; no moves = level-up moves), `u32 held item` (symbol hash, 0 none). The items the trainer uses follow, a `u32` symbol hash each. Offsets are from the record start; strings are NUL-terminated UTF-8. |
| `ENCM` | Optional: Remix Mode's wild encounters, laid out as `ENCT` (D-122). |
| `TRNM`, `TRNX` | Optional: Remix and Expert Mode's trainers, laid out as `TRNR` with 40 bytes per Pokémon (the header's second `u16` is that size, 0 in `TRNR`): the 20 bytes of `TRNR`, then `u32 ability symbol hash` (0 = by index), `6 x u8` IVs, `6 x u8` EVs, `u8 flags` (1 the IVs count, 2 the EVs, 4 the happiness), `u8 happiness`, `u16 0`. |
| `BTTR` | The Battle Tower's trainers (`Data/trainer_lists.dat`, the default list) and every trainer class: `u16 class count, u16 trainer count`, then per class 12 bytes: `u32 symbol hash, u32 name offset, u16 skill level, u16 base money`, then per trainer 16 bytes in list order: `u16 class, u16 0, u32 name offset, u32 greeting offset, u32 lose text offset`. Offsets are from the record start. Absent when the game has no such list. |
| `GALR` | The art gallery's statistics, from the sprite credits: `u16 artists, u16 species, u16 flags, u16 0, u32 Pokémon and fusions with a drawing`. Per artist with six sprites or more, most first, 16 bytes: `u32 name offset, u32 name offset of the species they drew most, u16 sprites, u16 that species, u16 sprites showing it, u16 0`. Per species from 1, 40 bytes: `u32 name offset, u16 fusions drawn, u16 0`, then its top five artists `u32 name offset[5], u16 sprites[5], u16 0`. Per Trainer Card flag, 56 bytes: `u32 name offset, u16 evolution line[10]`, then the top five artists of the line as above. Offsets are from the record start. |
| `E4RM` | League rematch teams (D-091): `u16 trainer classes, u16 0`, per class `u32 symbol hash, u16 first Pokémon, u16 how many`, then per Pokémon 24 bytes: `u32 species or fusion id, u8 level offset, u8 lowest rank, u8 nature (0xFF: random), u8 0, 4 × u16 MOVE index (0xFFFF: none), u32 item hash, u32 ability hash`. Left out unless map 315 is exported. |
| `EGGS` | Breeding (`mon/breeding.cpp`): `u16 count, u16 0`, then per `SPEC` entry, in its order, 20 bytes: `u16 steps to hatch, u16 egg groups (bit 0 Monster .. 12 Ditto, 13 Dragon, 14 Undiscovered), u16 first form in this build, u16 the same without an incense, u32 that incense's symbol hash (0 = none), u32 offset of the egg moves, u16 how many, u16 0`; the egg moves are `u16` `MOVE` indices |
| `EGGI` | Egg pictures: `u16 count, u16 0`, then `u16 id, u16 0, u32 offset, u32 size` each, then the pictures as in `mons.pak`. Id 0 is the plain egg, 1 on a species' own egg, 1000 to 1004 the cracks, 1005 a three-way fusion's egg |

The exporter also writes `build/packs/event_coverage.json`: command count, which commands
are ignored (audio, pictures, animations…) or unsupported, and every Script command or
script condition it could not translate, grouped by reason with a sample.

| `LCAP` | Optional (IF 6.9+). `u8 NB_BADGES, u8 count, u16 0`, then `count` × `u8` level caps from `Settings::LEVEL_CAPS_KANTO`, indexed by badge count. A Pokémon at or over the cap gains 60% EXP (`pbGainExpOne`); none at `NB_BADGES` badges. |

## map_NNN.pak (kind 2)

| Record | Layout |
|---|---|
| `MHDR` | `u16` × 12: map_id, width, height, tileset_id, tile_count, atlas_tiles, atlas_w, atlas_h, anim_count, anim_frame_count, layers (3), flags. flags bit0 = snap_edges (map metadata: the camera stays inside the map), bit1 = dark_map (dark until Flash or the Lantern is used), bit2 = a bike can be ridden here (outdoor or can_bicycle), bit3 = always_bicycle, bit4 = outdoor_map (Fly and Teleport work here). |
| `NAME` | UTF-8 map name (no terminator) |
| `LAYR` | `u16[layers][height][width]` local tile index into `TTAB` |
| `TTAB` | `tile_count` × 8 bytes: `u16 raw_tile_id, u8 passage, u8 priority, u8 terrain_tag, u8 flags, u16 ref`. flags bit0 = animated (ref = `ANIM` slot), bit1 = empty (draw nothing, ref = 0xFFFF); otherwise ref = atlas tile index. passage/priority/terrain are the RMXP tileset values for raw_tile_id, kept raw so passability can depend on runtime state (bridges, surfing). Entry for raw id 0 is always present. |
| `ANIM` | `anim_count` × 8 bytes: `u16 first_frame, u16 frame_count, u16 frame_ms, u16 reserved` |
| `ANFR` | `u16[anim_frame_count]` atlas tile index per animation frame |
| `ATLS` | `atlas_w × atlas_h` RGBA8 (r,g,b,a), row-major, unswizzled. 16 px tiles, 32 per row (atlas_w = 512), atlas_h as many rows as are used, ≤ 1024. The runtime swizzles into a PICA200 RGBA8 texture (sides rounded up to powers of two) at load. |

| `EVNT` | Events (below). Optional; a map without it has no events. |
| `ESCR` | Compiled command lists for every page in `EVNT` (below). |
| `CONN` | `u16 count, u16 reserved`, then `count` × 8 bytes: `u16 map_id, s16 dx, s16 dy, u16 reserved`. The other map's (0,0) lies at (dx, dy) in this map's tile coordinates. From `map_connections.dat`, normalised like `MapFactoryHelper.getMapConnections`. Connections to maps that were not exported are kept; the runtime treats them as closed edges. |
| `MWTH` | Only for outdoor maps with weather of their own: `u16 weather (GameData::Weather id_number), u16 chance in percent` |
| `CHDR`, `CHTX` | Character atlas for the event graphics on this map (below). Optional. |

Tile-graphic events (`graphic.tile_id >= 384`) add their tile to `TTAB`, so `EVNT` can refer
to it by local index.

### EVNT

Header: `u16 event_count, u16 page_count, u32 reserved`. Then `event_count` × 12 bytes:
`u16 id, s16 x, s16 y, u16 first_page, u16 page_count, u8 sight, u8 reserved`, sorted by id.
`sight` comes from the event name: `Trainer(n)` gives n (1–127), `Counter(n)` gives 0x80 | n, others 0. Then
`page_count` × 32 bytes, each event's pages in RMXP order:

| Offset | Field |
|---|---|
| 0 | `u8` condition flags: 1 switch1, 2 switch2, 4 variable ≥ value, 8 self switch |
| 1 | `u8` self switch (0–3 = A–D) |
| 2 | `u16` switch1, `u16` switch2, `u16` variable id, `u16` variable value |
| 10 | `u16` character sheet in this map's `CHDR` (0xFFFF = none or missing graphic) |
| 12 | `u16` local `TTAB` index of a tile graphic (0xFFFF = none) |
| 14 | `u8` direction, pattern, opacity, trigger, move_type, move_speed, move_frequency |
| 21 | `u8` flags: 1 walk_anime, 2 step_anime, 4 direction_fix, 8 through, 16 always_on_top, 32 door (event named "door", but not "OutdoorLight", or a doors graphic, D-059), 64 named graphic (character_name set, even if the file is missing) |
| 22 | 10 reserved bytes (zero). They held M3's default-state warp, removed in M4. |

### ESCR (map event scripts)

`u16 page_count, u16 reserved`, then one 8-byte entry per page in `EVNT` page order:
`u32 offset, u16 length, u16 route` (`route` = offset of the page's autonomous move route
inside the blob, 0xFFFF = none). Then the blobs. Each blob is self-contained: code, then the
move routes it uses, then its strings. All addresses inside a blob are `u16` offsets from the
blob start, so the runtime can copy a blob anywhere.

## Event bytecode

A stack machine. Values are int (s32), bool or string. Truthiness follows Ruby: only
`false` is false (0 is true). Conditions the exporter cannot translate push `false`.
Opcodes (`tools/exporter/lib/pif/bytecode.rb` and `src/world/script.h` must match):

| Op | Hex | Operands | Effect |
|---|---|---|---|
| END, JMP, JF, JF_KEEP, JT_KEEP, POP, DUP | 00–06 | `u16 addr` for jumps | control flow; `_KEEP` jumps leave the value for `&&` / `\|\|` |
| PUSH_I32, PUSH_STR, PUSH_BOOL | 10, 11, 19 | `s32`, `u16 str`, `u8` | literals |
| GET_SW, GET_VAR, GET_SELF, GET_EVENT_ID | 12–15 | `u16` / `u8` | game switch, variable, self switch, this event's id |
| SET_SW, SET_VAR | 16, 17 | `u16` | pop and store |
| GET_CHAR | 18 | `s16 target, u8 field` | character x, y, direction, screen x/y, …; field 6 = map id |
| EQ … MOD, NOT, NEG | 20–2C | | Ruby semantics: floor division and modulo |
| CALL | 30 | `u16 native, u8 argc` | call a native (below); pushes its result |
| TEXT | 40 | `u16 str, u8 flags` | show a message; flag 1 keeps it open for CHOICES |
| CHOICES | 41 | `u8 n, u8 cancel, u16 str × n` | pushes the chosen index; cancel 4 = "branch" |
| WAIT | 42 | `u16 frames` | 60 fps frames: the RMXP count × 3 (RMXP waits are in 1/20 s) |
| SWITCHES, VAROP, SELFSW | 43–45 | ranges, op, value | RMXP 121 / 122 / 123 |
| TRANSFER | 46 | `u8 dir, u8 fade` | pops map, x, y |
| SET_EVENT_POS | 47 | | RMXP 202 |
| MOVE_ROUTE, WAIT_MOVE | 48, 49 | `s16 target, u16 route` | RMXP 209 / 210 |
| ERASE, CALL_COMMON | 4A, 4B | `u16 id` | RMXP 116 / 117 |
| TONE, TRANSPARENT | 4C, 4D | | RMXP 223 / 208 |
| PIC_SHOW | 50 | `u8 number, u8 flags, i16 x, i16 y, u16 zoom_x, u16 zoom_y, u8 opacity, u16 str` | RMXP 231; flags 1: x and y are the centre, 2: x and y name variables |
| PIC_MOVE | 51 | as PIC_SHOW, with `u16 frames` (60 per second) for the name | RMXP 232 |
| PIC_ROTATE, PIC_ERASE | 52, 53 | `u8 number, i16 speed` / `u8 number` | RMXP 233 / 235 |
| PANORAMA | 54 | `u16 str, i16 hue` | RMXP 204, the picture behind the map (`Panoramas/<file>`, "" = none) |
| FOG | 55 | `u16 str, u8 opacity, u8 blend, u16 zoom, i16 sx, i16 sy` | RMXP 204, `Fogs/<file>` |
| FOG_FADE, FOG_TONE | 56, 57 | `u8 opacity, u16 frames` / `i16 r, i16 g, i16 b, u16 frames` | RMXP 206 / 205 |
| UNSUPPORTED, SCRIPT_UNSUPPORTED | 4E, 4F | `u16 code` / `u16 str` | reported once to the log, then skipped |

Strings: `u16 length`, bytes, NUL. Move routes: `u8 flags` (1 repeat, 2 skippable), then RMXP
move codes with packed arguments (14 jump `s8 s8`, 15 wait `u16`, 27/28 switch `u16`, 29/30
speed/frequency `u8`, 41 graphic `u16 sheet, u8 dir, u8 pattern`, 42 opacity `u8`); 0 ends.

Symbols (`:POTION`) compile to their FNV-1a 32-bit hash as a signed int. Script locals
(`x = 1` inside a Script command) live in game variables 4064–4095.

### Character atlas (CHDR + CHTX)

`CHDR`: `u16 atlas_w, u16 atlas_h, u16 sheet_count, u16 reserved`, then `sheet_count` × 8 bytes:
`u16 x, u16 y, u16 frame_w, u16 frame_h`. Each sheet is an RPG Maker character sheet,
4 patterns (columns) × 4 directions (rows: down, left, right, up), every frame downscaled 2×
like the tiles. `CHTX`: `atlas_w × atlas_h` RGBA8, row-major, unswizzled, up to
1024 × 1024. The clear border that all 16 frames of a sheet share is cut off: evenly left and right,
and at the top (frames taller than 16 px stay taller). Sheets are placed skyline style, tallest first,
at the width (64 to 1024) that gives the smallest power-of-two texture.

Tile images: RMXP 32 px art downscaled 2× (top-left pixel of each 2×2 block; non-uniform blocks
are reported by the exporter as "lossy"). Autotiles are composed with the game's own
`AUTOTILE_PATTERNS` (read from the user's scripts) and Essentials' frame rules: one frame per
96 px column (or per 32 px column for 32 px-high autotiles), 250 ms per frame unless the
filename ends in `[n]` (n × 50 ms). Identical tile images are stored once.

## mons.pak (kind 3)

Battler sprites, written by `src/convert/sprite_export.cpp`, read by
`src/mon/sprite_pack.cpp`. Everything the game has is in it, about 400,000 sprites (D-101), so the
runtime loads only `MHED` and the artists' names. It reads a head's index rows when needed, keeps
those of the last 12 heads, and reads sprites from the open file on demand.

| Record | Layout |
|---|---|
| `MIDX` | `u32 count, u32 0`, then `count` × 16 sorted by key: `u32 key` (`head << 16 | body` for a fusion, `dex << 16` for an unfused species), `u32 offset` into `MDAT`, `u32 size`, `u8 source` (0 custom, 1 autogen, 2 base), `u8 colours`, `u16 author` (1-based index into `MAUT`, 0 = no credit). |
| `MALT` | The alternates: the same rows sorted by key, then letter, with `u8 letter` in place of `source`: 0 for a file without a letter (`25.6.png`), 1 for `a`, 26 for `z`, 27 for `aa`, as the game counts. A pick, on a Pokémon and in saves, is letter + 1, or 0 for the main sprite. |
| `MHED` | Where each head's rows are: `u32 count`, then `u16 head, u16 0, u32 first, u32 n` in `MIDX`, `u32 first, u32 n` in `MALT`, sorted by head. An unfused species counts as a head. |
| `MART` | For the art gallery: `u32 count`, each artist's number of main sprites as `u32`, then those sprites' keys, artist after artist in `MAUT`'s order. |
| `MAUT` | Optional (older packs lack it). `u32 count`, then `count` NUL-terminated UTF-8 artist names from the game's `Data/sprites/Sprite_Credits.csv (Sprite Credits.csv before 6.9)`, the Discord `#tag` removed. A custom fusion sprite is credited by its file name (`head.body` plus letter), an unfused species by its number; autogenerated and fallback sprites get no credit, as in the game. |
| `MDAT` | Sprite blobs, each a zlib stream (RFC 1950, Adler-32 checked) of: `u8 n` opaque colours, `n` × RGBA8 (r,g,b,a), then 96×96 `u8` palette indices, row-major (index 0 transparent; source alpha < 8 is transparent). Colours past 255 are reduced by dropping low bits. |

The Ruby exporter (`tools/exporter/lib/pif/sprite_export.rb`) is the reference for the main sprites
and writes only `MIDX`, `MAUT` and `MDAT`; the runtime then reads the index through once and has no
alternates or exhibitions. Which sprite is the main one: D-028. Back sprites are the front mirrored at draw time, as upstream.

## audio.pak (kind 4)

Music and sounds (D-058), written by the converter (`src/convert/audio_export.cpp`; the Ruby
exporter with `--audio-raw` writes the same bytes), read by `src/audio/pack.cpp`. The tables are
loaded; each sound is streamed or decoded from the file when it plays. Sounds are the game's own
files, copied as they are (D-065): Ogg Vorbis, MP3, or WAV (PCM 8/16/24-bit or Microsoft ADPCM),
decoded by `src/audio/decoder.cpp`. The Ruby exporter without `--audio-raw` transcodes to Ogg
Vorbis with ffmpeg instead. Every track loops from the start, as RPG Maker XP does.

A sound's key is FNV-1a of `"<cat>/<name>"`: `cat` is `bgm`, `me`, `se`, `cry` or `bgs`, and `name` is the
name as the game plays it without directories or extension, ASCII lower-cased (`bgm/pallet town`).
Cries use the species id number (`cry/25`), and a fusion cries with its head's cry.

| Record | Layout |
|---|---|
| `AIDX` | `u16 count, u16 0`, then `count` × 16 sorted by key: `u32 key`, `u32 offset` into `ADAT`, `u32 size`, `u8 category` (0 BGM, 1 ME, 2 SE, 3 cry, 4 BGS), `u8 codec` (0 Ogg Vorbis, 1 MP3, 2 WAV, from the file's first bytes), `u16 0`. |
| `AMAP` | `u16 count, u16 0`, then per map 12 bytes: `u16 map id`, `u8 autoplay`, `u8 volume`, `u8 pitch`, `u8 0`, `u16 0`, `u32 BGM key` (0 = none). |
| `ABGS` | The maps that start a background sound (autoplay BGS), laid out like `AMAP`: key 0 silences it. Maps that aren't listed leave it alone. |
| `ATRN` | `u16 count, u16 0`, then per trainer type 8 bytes: `u32 type symbol hash`, `u32 battle BGM key`. |
| `ADEF` | `u32` keys in `audio::Default` order: wild BGM, trainer BGM, wild victory, trainer victory, leader victory, capture ME, evolution BGM, evolution ME, cursor SE, decision SE, cancel SE, buzzer SE, save SE, heal ME, item ME, title BGM (IF's GenOneStyle title track), credits BGM (`Scene_Credits::BGM`), surf BGM, bicycle BGM. 0 = none; older packs end earlier. |
| `ADAT` | The sound files, 4-byte aligned. Last in the file. |

## ui.pak (kind 5)

The Fusion Lab UI font (D-062), written by the converter (`src/convert/font_export.cpp`) from the
user's game `Fonts/` folder, read by
`C2dPainter::load_ui_pack`. Optional: without it, the pixel style draws with the system font.

| Record | Contents |
|---|---|
| `FNT0` | Power Green at 13 px (the game's message font, its native size) |
| `FNT1` | Power Green Small at 11 px |

Each record: `u16 count, u8 size, u8 ascent, u16 atlas_w, u16 atlas_h`, then `count` glyph
entries of 16 bytes sorted by code point (`u32 cp, u16 x, u16 y, u8 w, u8 h, i8 ox, i8 oy,
u8 advance, u8 0, u16 0`), then `atlas_w * atlas_h` coverage bytes (0 or 1: the font is drawn
without anti-aliasing so every pixel is on the 1x grid). Code points cover ASCII, Latin-1 and the
handful of symbols the game's text uses; ▼▲▶◀, … and curly quotes are drawn by hand in the tool.
The converter rasterises the outlines itself (pixel centres, non-zero winding), which matches
FreeType's own mono rendering. The older `tools/skin/ui_pack.py` (Pillow) differs on 38 accented
letters, where Pillow draws the upper accent pixel one row too high.

## Save file (`game.sav`, D-047)

Three save slots (D-061) in `sdmc:/3ds/pif3ds/`: slot 1 `game.sav` (the single save's old name, so an existing save is slot 1), slot 2 `game2.sav`, slot 3 `game3.sav`, each with its own `.tmp` and `.bak`. `options.dat` (`"PIFO"`, version 3) keeps the last played slot in byte 11.

Little-endian. Header (16 bytes): `"PIFS"`, `u16 version` (1), `u16 0`, `u32 payload size`, `u32 CRC-32 of the payload`. The payload is a list of sections, each `u32 fourcc, u32 size` and its bytes; readers skip sections they don't know. Strings are fixed-size, NUL-padded.

| Section | Contents |
|---|---|
| `PLAY` | `char name[32]`, `s32 player_character, money`, `u32 trainer_id, rng state`, `u16 badges`, `u8 flags` (bit0 Pokédex, bit1 running shoes, bit2 menu disabled), `u32 play seconds`, `s32 center map, x, y, dir`, `s32 map, x, y, dir` (where the player stands) |
| `LOCN` | `char map_name[48]` (for the Continue card) |
| `OUT2` | `u32 clothes, hat` (symbol hash of the outfit id, 0 = the gender's outfit / no hat), `u16 n` × `u32` owned outfits (hash; hats have a flag bit flipped, `GameState::kHatBit`). Older saves have `OUTF` instead: `u8 clothes` (0 red, 1 leaf, 2 pikajamas, 0xFF default), `u8 owned` bits; it is still read. |
| `TOWN` | `u8 x, y`: the player's square on the town map; left out while it is unknown. |
| `SWCH` | switches as `u32[128]` (bit n = switch n) |
| `VARS` | `u16 n` × (`u16 id, s32 value`) for non-zero numbers, then `u16 n` × (`u16 id, char text[48]`) for text variables (only in older saves; now 0) |
| `TEXT` | text variables: `u16 n` × (`u16 id, u8 length, bytes`), at most 127 bytes each |
| `CARE` | the two Day Care places: `u8 taken`, then `u8 level when left there` and the Pokémon as in `PRTY` |
| `DEGG` | the Day Care's egg: `u8 it waits, u16 steps with both Pokémon there` |
| `FELD` | `u16 Repel steps left, u8 flags` (1 Black Flute, 2 White Flute, 4 Strength used, 8 surfing, 16 on the bike), `u8` shape surfed on, `i32 map, x, y, direction` an Escape Rope leads to (map 0 = nowhere) |
| `QUES` | `u16 rewards handed out` (a bit per questman reward), then `u16 n` × (`u32 quest id hash, u8 done`) |
| `KEPT` | the Pokémon Cerulean's police officer keeps, as in `PRTY`; only if there is one |
| `SELF` | `u16 n` × (`u32 key, u8 on`): self switches, key = map(12 bits) << 20 | event(18) << 2 | letter, + 1 |
| `TIME` | `u16 n` × (`u32 key, s64 time`): pbSetEventTime |
| `BAG ` | `u16 n` × (`u32 item symbol hash, u16 quantity`) in the order obtained |
| `PRTY` | `u8 n` × Pokémon |
| `PCBX` | `u16 n` × (`u16 slot` (box × 30 + index, below 1,200: 40 boxes since D-103, 8 before), Pokémon) |
| `BOXN` | `u8` box shown last, `u8 n` × (`u8 box`, name) for the boxes the player renamed. Older saves have none: box 1 and "Box N" |
| `DEX ` | `u32 n` × `u32 species id` seen, then the same for owned (fusion ids included) |
| `CHAL` | `u8` lowest difficulty played on (0 Easy, 1 Normal, 2 Hard), `u8` challenge options: 1 level caps, 2 set style, 4 no reviving, 8 no heals in battle, 16 no heals outside (D-121). The difficulty now and the autosave options are the game's own switches and variables. Without it: Normal, all off. |
| `MODE` | `u8` flags (1: New Game+ unlocked), `u8` seed count, then a `u32` randomizer seed each: wild Pokémon, trainers, gym types, items, TMs (D-123). Which mode a game has is in its switches. |
| `FOLW` | who walks with the player (D-127): `u8 n` × (`u16 map, event` they came from, `u32 name hash, u16 common event, u32 PICT name of the sheet, u8 frame width, height, direction, i32 map, x, y`) |
| `REGI` | registered items (D-128): `u8 n` × `u32 item symbol hash` |
| `MEMO` | hats and Trainer Memos (D-129, D-130), one per Pokémon that has either, found by its place (party, box, Day Care and so on), so the Pokémon record below didn't grow |
| `WALL` | wallpapers (D-131): the boxes' and those won in the lottery |
| `PCIT` | items in the player's PC: `u16 n` × (`u32 item symbol hash, u16 quantity`). Without it, one Potion |
| `LRND` | Empty. The save's Pokémon carry their learned moves (D-117); without it they are given the moves they know. |

A Pokémon is 106 bytes: `u16 body, head`, `u8 level, nature, gender (bits 2-6: Hidden Power type + 1, bit 7: an egg), happiness`, `u32 exp, personal_id, owner_id`, `u8 iv[6], ev[6]`, `u16 ability`, `u8 ability_index`, `u8 shiny (bit 0: shiny, bits 1 and 2: the body, the head of a fusion were, bit 6: learned moves follow, bit 7: a sprite pick follows)`, `u16 moves[4]`, `u8 pp[4], pp_ups[4]`, `u16 hp`, `u16 stats[6]`, `u8 status, status_count`, `u16 item, obtain_map`, `u8 obtain_level, ball`, `u32 body_exp, head_exp`, `char nickname[24]`, then for eggs `u16` steps, with bit 7 `u8` sprite pick, and with bit 6 `u8` count and that many `u16` moves it once knew.

## wear.pak (kind 6)

The player's pictures (D-099), the game's own PNG files, read from the card when needed.

- `WIDX`: `u32 count`, then per file `{u32 symbol hash of its name, u32 offset in WDAT, u32 size}`, sorted by hash. The PC boxes' wallpapers are here too, as `wallpaper_<n>` (D-131).
- `WDAT`: the files, each padded to 4 bytes.

Names, with action = `walk`, `run`, `bike`, `surf`, `dive` or `trainer` (from the front): `base_<action>_<skin>` (`default`, `1` to `6`), `clothes_<action>_<id>` (id `temp` = what stands in for a missing picture), `hair_<colour>_<id>`, `hair_trainer_<colour>_<id>`, `hat_<id>`, `hat_trainer_<id>`.

## dex.pak (kind 7)

What the Pokédex says (D-104), read from the card when a page opens. Only `DHED` stays in memory.

- `DHED`: `u32 rows`, then the `u32` key of every 128th row of `DIDX`.
- `DIDX`: per row `{u32 key, u32 offset in DTXT, u16 size, u8 pick, u8 0}`, sorted by key, then pick. A species' key is its number (three-way fusions from 60000), a fusion's `head << 16 | body`. `pick` is the drawing the entry was written for, numbered as in mons.pak (letter + 1); 0 for a species. A drawing may have several rows.
- `DTXT`: NUL-terminated UTF-8 texts. A species: category, entry, then the sentences (`all_entries.json`) its fusions' generated entries are made of. A fusion: the entry, with `POKENAME` where its name goes, and who wrote it.

mons.pak doesn't name the main sprite's letter. The app finds its entries as those whose pick isn't one of the alternates.

## battle.pak (kind 8)

Battle backgrounds and animations (D-105), read by `src/battle/fx_pack.h`. The tables stay in memory; pictures and animations are read when needed. `0xFFFF` is "none" for every number of a picture, sheet or animation.

- `BPIC`: per picture `{u32 offset in BDAT, u32 zlib size, u16 texture width, height, u16 width, height, u8 format (0 = RGB565, 1 = RGBA8), u8 0, u16 0}`. The data is the texture as the GPU has it (Morton order), as one zlib stream.
- `BSHT`: per sheet `{u16 picture, u16 cells, u32 first cell}`. `BCEL`: per cell `{u8 pattern, u8 x, y (in its 96x96 square), u8 w, h, u8 0, u16 x, y (in the picture)}`.
- `BANX`: per animation of the game, by number, `{u32 offset in BDAT, u32 zlib size, u32 size}`; size 0 = there is none.
- `BMOV`: per move `{u32 symbol hash, u16 animation when our side uses it, u16 when the foe does, u8 flags, u8 0}`, sorted by hash. Flags 1 and 2: that side's is the move's own, so later hits use the next numbers. 4: the foe's was drawn for the foe's side, with the target where the user is.
- `BCOM`: `{u32 hash of the name after "Common:", u32 animation}`.
- `BMAP`: per map `{u16 id, u16 pictures[5][3]}`: the background, the ground where nothing special is underfoot, the background's own ground, then the background and ground on water, each by day, in the evening and at night. The last row, map 0, is for maps not listed.
- `BENV`: `u16 pictures[64][3]`, the ground by terrain tag. `0xFFFF`: the map's; `0xFFFE`: the background's own.
- `BDAT`: the zlib streams.

An animation: `u16 sheet, u8 frames, u8 timings`, the timings, `u16 first cell` for each frame and the end, then the cells.

- A timing is 24 bytes: `u8 frame, type (0 sound, 1 and 2 set and change the plane behind, 3 and 4 the one in front), volume, pitch`, `u32 sound key (0 = the user's cry)`, `u16 picture`, `s16 x, y`, `u8 duration`, `u8 set` (bits 0-3 colour, 4 opacity, 5 x, 6 y: which of these a change is about), `u8 rgba[4], opacity`, 3 bytes 0.
- A cell is 28 bytes, in PC pixels: `s16 x, y, zoom x, zoom y (percent), angle`, `u8 slot (0 = the user itself, 1 = the target)`, `u8 pattern (255 = the user's picture, 254 = the target's)`, `u8 opacity`, `u8 mirror | blend << 1 | priority << 3`, `u8 focus (1 = target, 2 = user, 3 = both, 4 = screen)`, `u8 rgba[4]`, `u8 grey`, `s16 tone[3]`, `u16 0`.
