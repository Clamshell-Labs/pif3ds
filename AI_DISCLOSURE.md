# AI use disclosure

The code of PIF-3DS is mostly written with AI. The interface art and the 3D DNA Splicer are made by a person.

Clamshell Labs uses Claude, an AI model made by Anthropic, for implementation, debugging, refactoring,
testing, documentation and the website.

## What people do

A person decides what gets built and how it should look, and plays the app on a real New 3DS.
Not every change is read line by line by a person, or tried on a console before it's released. If
something is broken, please [open an issue](https://github.com/clamshell-labs/pif3ds/issues).

## How changes are checked

- Automated tests and a build of the app run on every push to `main`. The Windows converter is also
  built, attacked with broken files and run on real Windows.
- Battle, fusion, encounter and trainer rules are compared with the results of the PC game's own code.
  These checks need a copy of the game, so they run outside GitHub.
  [How to run them](docs/DEVELOPMENT.md#export-game-data)

## Art and sound

- **Interface art:** made by a person at Clamshell Labs, who remade and hand-corrected the first drafts that
  Claude's scripts drew. The app draws the other buttons and cards with code written with Claude, based on
  that person's pieces.
- **3D DNA Splicer** on the HOME Menu banner: modelled by a person at Clamshell Labs, without AI.
- **Clamshell Labs logo**, and the placeholder icon and banner used in test builds: drawn by Claude.
- **Infinite Fusion logo and app icon artwork:** by ItzBadBones.
- **The game's sprites, maps and music:** from the player's own copy of Infinite Fusion. This project doesn't
  use AI to make or change them.

## In the app and the converter

Neither one contains or contacts an AI model. The same game files always give the same packs. Where the
code says "AI", it means the rules that choose a trainer's moves in battle, which follow the PC game's.

## In this repository

Most commits made with Claude name it as a co-author. Prompts, chat transcripts and temporary agent
files are left out, because they aren't project source.

Bug reports and contributions are judged on their technical quality, whether or not AI tools were used.
