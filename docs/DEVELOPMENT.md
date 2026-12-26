# Development

For building PIF-3DS from source. To install and play it, see the [README](../README.md).

## Build

### One command (Docker, recommended)

Requires Docker only. The image is `devkitpro/devkitarm` plus `makerom` and
`bannertool` built from tagged sources (`tools/docker/Dockerfile`).

```sh
make docker          # builds the image once, then: make all cia test
```

Outputs:

| File | Use |
|---|---|
| `build/3ds/pif3ds.3dsx` | Homebrew Launcher / 3dslink (dev builds) |
| `build/3ds/pif3ds.cia`  | Install with FBI or similar; requests 124 MB + 804 MHz + L2 on New 3DS |
| `build/host/run_tests`  | Host unit tests (also run by `make test`) |

Behind a TLS-intercepting proxy, pass its CA when building the image:
`EXTRA_CA_FILE=/path/ca.crt scripts/docker-build-image.sh`.

### Local devkitPro install

Install devkitPro with the `3ds-dev` group ([instructions](https://devkitpro.org/wiki/Getting_Started)),
then `make home-menu-art` once (fetches the icon and logo and builds the 3D banner; needs curl, Pillow and gltflib) and `make` / `make cia` (needs `makerom` and `bannertool` on `PATH`) / `make test`.
Host tests need only a C++17 compiler: `make test`.

### Windows converter

```sh
sudo apt install g++-mingw-w64-x86-64-posix libz-mingw-w64-dev    # Ubuntu 24.04 gives the same bytes as CI
make icon-art          # the converter's icon: the game's with a badge (needs curl and Pillow)
make win-converter     # build/win/PIF-3DS-Converter.exe
make -j4 fuzz          # attack the parsers with broken files; GAME=folder MAPS=42,78 for a real game
```

`make win-converter-wine` makes a build **without the sandbox**, only for trying the window and the
conversion under Wine. Never give it to anyone. The sandbox is tested on Windows in CI
(`.github/workflows/windows-converter.yml`). `--convert GAME --out FOLDER` converts without the window.

A new parser, or a new field read from the game, needs a limit in `src/convert/limits.h` if it can
grow, and file access through `src/convert/fs.h`. See [PC_CONVERTER_SECURITY.md](PC_CONVERTER_SECURITY.md).

## Export game data

`make export` builds and runs the C++ converter in `src/convert`, the same code the 3DS runs at
setup. It needs a C++17 compiler and zlib on Linux (or WSL). Point it at your own Infinite Fusion
folder (the one containing `Data/` and `Graphics/`):

```sh
make export GAME=/path/to/InfiniteFusion            # every map and sprite; sounds for the story so far (D-067, D-101)
make map-check                                         # then: do all doors, warps and map edges lead somewhere?
make export GAME=/path/to/InfiniteFusion MAPS=42,78  # pick map ids
make export GAME=... LOGO=/path/to/logo.png            # or any logo PNG
make export GAME=... EXPORT_ARGS="--species 1-151"     # species scope (default: all of them)
make export-ruby GAME=/path/to/InfiniteFusion          # the reference Ruby exporter (Ruby 3.1+, ffmpeg for audio)
make pack-golden GAME=/path/to/InfiniteFusion          # C++ packs against the Ruby exporter's, record by record
make golden GAME=/path/to/InfiniteFusion               # check fusion rules against the game's own Ruby
make encounter-golden GAME=/path/to/InfiniteFusion     # wild encounter rules against the game's own code
make battle-golden GAME=/path/to/InfiniteFusion        # replay battles from the game's own engine: EXP, catching, running, then the foe's AI (BATTLES=300)
ruby tools/golden/battle_golden.rb --help                # one option worth knowing: --moves HAZE,UTURN tests chosen moves
make trainer-golden GAME=/path/to/InfiniteFusion       # trainer parties against the game's, then the Brock fight with sample teams
```

The converter writes these to `build/packs/` (about 200 MB in all):

- `data.pak` and one `map_NNN.pak` per map.
- `mons.pak`: a 96 px battler for every species and fusion pair, and all alternates (D-028, D-101).
- `audio.pak`: the music, jingles, sound effects and cries the maps use, in the game's own formats (D-065).
- `wear.pak`: the player's clothes, hats and hairstyles (D-099).
- `dex.pak`: what the Pokédex says (D-104).
- `battle.pak`: battle backgrounds and what moves look like (D-105).
- `ui.pak`: the fonts.
- `convert.stamp`: which game files and converter version the packs came from.
- `sprites.stamp`: what `mons.pak` was made from, so a later conversion can keep its sprites (D-080).

`make export-ruby` also writes a `manifest.json` (source version, sizes, CRCs, lossy tiles, events,
warps, missing graphics), `event_coverage.json` (what the event compiler could not translate) and
previews in `build/preview/`. It caches decoded PNGs in `build/cache/`.

For Azahar, copy the contents of `build/packs/` to `~/.local/share/azahar-emu/sdmc/3ds/pif3ds/packs/`.

## Run

- **Emulator:** open `build/3ds/pif3ds.3dsx` in [Azahar](https://azahar-emu.org)
  (System → New 3DS mode on, which is the default). Or install the `.cia` and launch it.
- **Hardware via 3dslink:** start the Homebrew Launcher, press **Y** (NetLoader), then
  `make run` (or `make run 3DS_IP=192.168.x.y` if discovery fails). stdout is streamed
  back to your terminal (`3dslink -s`).
- **Hardware via CIA:** copy `pif3ds.cia` to the SD card and install with FBI.
- **One-file install:** `make cia-bundled` (after `make export`) builds `build/3ds/pif3ds-bundled.cia` with the
  packs inside, so nothing else needs copying. It contains game data: keep it for your own console, never
  publish it. Packs on the SD card take priority over the bundled ones.

## Layout

```
src/app        entry point / scene wiring (3DS-only)
src/core       portable core: arena, pack reader, crc32, texture swizzle
src/platform   libctru-facing code (system info, file reading, coroutine); host/ = PC versions for tests
src/mon        Pokémon data, fusion, evolution, trainer parties (host-testable)
src/battle     battle engine, AI, BattleSession coroutine (host-testable)
src/ui         touch tracker, immediate-mode widgets, painter interface (host-testable)
src/screens    bottom-screen screens: summary, choices, battle, evolution (host-testable)
src/world      maps, events, connections, player movement (host-testable)
src/gfx        citro2d tilemap and character renderers, minimap
src/convert    converter from game files to packs (3DS and PC)
src/audio      sound playback and decoders
src/update     self-update manifest and SHA-256 (host-testable)
tools/convert  pif_convert, the converter's PC command line
tools/winconvert the Windows converter: window, sandboxed worker, and their rules
tools/fuzz     attacks the converter with broken game files
tools/exporter reference Ruby exporter (export.rb, lib/pif, test/)
tests/         host unit tests (no 3DS APIs)
tools/docker   toolchain image
tools/audit    Phase 0 data-audit scripts (Ruby)
tools/ci       CI checks (CIA exheader)
tools/meta     generator for the placeholder icon/banner in meta/
meta/          RSF, 3D splicer model, placeholder icon and banner
docs/          guides, FINDINGS, FEASIBILITY, DECISIONS, FORMATS
```

Rule: `core`, `world`, `mon`, `battle` and `convert` never include `<3ds.h>`, so they compile and
test on a PC.
