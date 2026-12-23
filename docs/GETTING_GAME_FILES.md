# Getting the official Infinite Fusion files

PIF-3DS ships **no game files**. You give it your own copy of *Pokémon Infinite Fusion*, and
the converter on your PC turns it into files the 3DS can run. This page says where to get a real
copy.

> **Infinite Fusion is free.** If anyone asks you to pay, or a download comes as an `.exe`
> "installer" from a random site, it isn't the real game.

## 1. Only use the official sources

The Infinite Fusion team **does not have a website**. They say so in their own install
guides, and they name `pokemoninfinitefusion(dot)net` as a fake. Sites with "infinite fusion"
in their name, app stores, Softonic-style download portals and YouTube description links are
**not** official. Some bundle adware or malware.

Official places (all linked from each other):

| Source | What it's for |
|---|---|
| **Discord: https://discord.gg/infinitefusion** | The team's home. Its download and FAQ channels link the current install guides. Start here if anything below is out of date. |
| **Install guides by the team's tech helpers (`PIF-Tech` on hackmd.io):** [Lightweight installer](https://hackmd.io/@PIF-Tech/PIFLightweightInstaller), [Alternate download (preloaded)](https://hackmd.io/@PIF-Tech/AltDownloadGuide) | The step-by-step guides the Discord points to. |
| **GitHub: https://github.com/infinitefusion/infinitefusion-e18** | The game's official open-source repository. The `releases` branch holds the released game. |
| Wiki: https://infinitefusion.fandom.com/ | Help and information, not downloads. |

If a link here ever disagrees with the Discord, trust the Discord.

## 2. Get the game on your PC

Pick one.

**A. Preloaded download (recommended).** Follow the
[Alternate download guide](https://hackmd.io/@PIF-Tech/AltDownloadGuide). It's the full game
with **all sprites already included**, which the converter needs so the 3DS can show every fusion offline.

**B. Lightweight installer (Windows).** Follow the
[Lightweight installer guide](https://hackmd.io/@PIF-Tech/PIFLightweightInstaller): extract the
zip into your Downloads folder (not OneDrive, Desktop or Documents), keep the folder named
`InfiniteFusion`, run `INSTALL_OR_UPDATE.bat` and wait until it finishes. Run the same file later
to update. Open the game once on PC to check that it works.

**C. Linux.** Download the `releases` branch from the official GitHub repository
(Branch: `releases` → Code → Download ZIP). The game doesn't need to run on your computer: the
converter only needs the files.

Then check the version: open `Data/Scripts/001_Settings.rb` in a text editor and look for
`GAME_VERSION_NUMBER`. PIF-3DS is tested with 6.9.5. A newer version usually
works.

## 3. Convert it

Follow [Convert and install](../README.md#convert-and-install) in the README. Only the converted
packs go on the SD card. The 3DS doesn't need the game itself.

## Why not just include the files?

The game, its sprites and its music belong to the Infinite Fusion team, the sprite artists and
the rights holders of Pokémon. PIF-3DS is an unofficial, free port: it only contains its own code
and converts the copy you got from the official sources. Please support the Infinite Fusion team
and its artists. Every sprite in the 3DS port shows its artist's name.
