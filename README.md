# PIF-3DS

An unofficial port of *Pokémon Infinite Fusion* to the **New Nintendo 3DS**.

> **No game files are included.** You bring your own copy of Infinite Fusion, which is free, and
> PIF-3DS converts it into files the 3DS can run. This is a personal project. It isn't affiliated
> with Nintendo, Game Freak, Creatures or the Infinite Fusion team.

## What it is

Infinite Fusion is a fan game for PC where any two Pokémon can be fused into one. PIF-3DS plays it
on the 3DS as a native app, with touch menus on the bottom screen.

**Playable now:** the start of the game, from Pallet Town through Cerulean City and
Vermilion City to Lavender Town, Celadon City, Fuchsia City with its Safari Zone, Saffron City with Silph Co., Cinnabar Island with the Seafoam Islands and Mt. Ember, on to Victory Road, the Pokémon League and the credits, then the Sevii Islands with diving and the Sealed Chamber, all of Johto the PC game has, Mt. Silver, the Cerulean Cave, Mt. Moon's summit, the moon islands, Crimson City, the Battle Factory, the Battle Tower, the art gallery and the Secret Garden. That includes wild and trainer battles, catching, breeding, evolution, fusing and
unfusing, trades, shops, PC boxes, the story scenes in that area, music, and three save slots. You can
play it in Classic, Remix, Expert or Randomized mode, on Easy, Normal or Hard, with true double battles
and partners. You can walk through the rest of the world's maps, but their story isn't playable yet.

## Background

The PC game is written in Ruby on RPG Maker, and its engine doesn't fit the 3DS. PIF-3DS has two parts:

- **The game app** is a new engine written in C++. Its battle, fusion, encounter and trainer rules
  are checked against the original game's own code.
- **The converter** turns the PC game's maps, sprites, scripts and sounds into compact files called
  packs. It runs on a Windows or Linux PC.

The port is based on Infinite Fusion **6.9.5**. Other versions usually work.

## What you need

- A **New** 3DS, New 3DS XL or New 2DS XL with custom firmware and
  [FBI](https://github.com/Steveice10/FBI). The original 3DS and 2DS aren't supported.
- Your own copy of Infinite Fusion. [Getting the official game files](docs/GETTING_GAME_FILES.md)
  lists the safe places to download it.
- `pif3ds.cia` from the [Releases page](https://github.com/clamshell-labs/pif3ds/releases). If
  nothing is there yet, [build it yourself](docs/DEVELOPMENT.md#build). Or scan the
  [QR code](#install-with-a-qr-code).
- A Windows or Linux PC to convert the game, and about 780 MB free on the SD card for the packs.
- For sound, the file `sd:/3ds/dspfirm.cdc`. If you don't have it, run the DSP1 homebrew app once to
  create it. Without it the game is silent.

## Convert and install

Your PC converts the game in a few minutes, and the finished packs go on the SD card.

### On Windows

Needs Windows 10 or 11, 64-bit.

1. **Download `PIF-3DS-Converter.exe`** from the
   [Releases page](https://github.com/clamshell-labs/pif3ds/releases), and nowhere else. If nothing
   is there yet, [build it yourself](docs/DEVELOPMENT.md#windows-converter).
2. **Open it.** Windows says "Windows protected your PC" because the program isn't signed. You can
   [check that your copy is the real one](docs/PC_CONVERTER_SECURITY.md#check-your-copy), then choose
   *More info* → *Run anyway*.
3. **Pick your game:** the folder with `Data` and `Graphics` in it, or the zip.
4. **Pick your 3DS's SD card**, if it wasn't found by itself, and press *Convert*. The packs go to
   `3ds\pif3ds\packs` on the card. Without a card reader, pick any folder and copy the packs there
   over FTP later.
5. **Install the app** and play: steps 4 to 6 [below](#on-linux).

The converter works offline and reads game files in a locked-down process, so a tampered copy of the
game can't harm your PC. [How that works, and its limits](docs/PC_CONVERTER_SECURITY.md).

### On Linux

This also works in [WSL](https://learn.microsoft.com/windows/wsl/install). The converter doesn't
build on macOS yet.

1. **Install the tools.** On Ubuntu or WSL:

   ```sh
   sudo apt install git make g++ zlib1g-dev curl
   ```

2. **Get the code:**

   ```sh
   git clone https://github.com/clamshell-labs/pif3ds.git
   cd pif3ds
   ```

3. **Convert your game.** Use the folder that contains `Data` and `Graphics`, unzipped:

   ```sh
   make export GAME="/path/to/InfiniteFusion"
   ```

   In WSL, `C:\Users\you\Downloads\InfiniteFusion` is
   `/mnt/c/Users/you/Downloads/InfiniteFusion`. The packs are written to `build/packs/`.

4. **Copy to the SD card**, with a card reader or over FTP. Copy everything in `build/packs/`:

   ```
   sd:/cias/pif3ds.cia
   sd:/3ds/pif3ds/packs/    (data.pak, mons.pak, map_042.pak, ...)
   ```

   Don't copy the game itself. The 3DS doesn't need it.

5. **Install the app.** Open FBI, go to SD → `cias` → `pif3ds.cia`, and choose *Install and delete
   CIA*.
6. **Play.** Open PIF-3DS from the HOME Menu. It finds the packs and goes straight to the launch
   screen.

If the app says *"No converted packs or game files were found"*, check that the packs are in
`sd:/3ds/pif3ds/packs/`, not in a folder inside it.

Packs contain game data, so keep them to yourself and don't share or upload them.

## Install with a QR code

<img src="site/qr.svg" alt="QR code that installs the newest pif3ds.cia" width="246">

Scan this on your 3DS with FBI (*Remote Install* → *Scan QR Code*) or 3DS-DL. It always gets the latest
release. It installs only the app, so you still need to [convert your game](#convert-and-install) and
copy the packs to the SD card.

## Updating

When a new release is out, the launch screen shows "Version x is out: tap to update". Tap it to
download and install the update. Your saves and packs are kept. Some updates need you to
[convert your game](#convert-and-install) again for everything new: the release's notes say so. Back up your
saves first, because an older version may not read a save from a newer one. You can also install a newer
`pif3ds.cia` over the old one with FBI.

## Website

`site/` has the launch page and a version of the converter that runs in the browser. The code has no game
art. The published site shows a few credited screenshots. [How to build it](site/README.md)

## More

- [How to play](docs/HOW_TO_PLAY.md): screens, controls and options
- [Getting the official game files](docs/GETTING_GAME_FILES.md)
- [Security of the Windows converter](docs/PC_CONVERTER_SECURITY.md)
- [Development](docs/DEVELOPMENT.md): building from source, tests and code layout
- [AI use disclosure](AI_DISCLOSURE.md): most of the code is written with AI, and how it's checked
- [Design decisions](docs/DECISIONS.md), [file formats](docs/FORMATS.md) and
  [findings about the original game](docs/FINDINGS.md)

## License

Copyright © 2026 Clamshell Labs. The code is free software under the [GNU GPL, version 3](LICENSE).

It doesn't cover the 3DS model in `site/model`, which is [non-commercial](site/model/LICENSE.txt), or the
code in `third_party` folders, which keeps its own licenses. It gives no rights to Infinite Fusion,
Pokémon or their art and music, which belong to their owners.
