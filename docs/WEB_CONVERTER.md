# The converter as a website

`src/convert` compiles to WebAssembly unchanged, runs in a page with no server behind it, and
makes the same packs as the PC converter. The page is `site/convert`, part of [the website](../site/README.md).

Tested 2026-12-23 with the full 6.9.5 game (28,673 files) on a 4-core Linux machine, converter
version 33. "Same" means byte for byte against `pif_convert data --all` (751 files, 879 MB).

| | Game from | Packs saved to | Time | Largest process | Packs |
|---|---|---|---|---|---|
| Native converter | folder | folder | 5 min 23 s | 125 MB | reference |
| Chromium | folder | chosen folder, real picker | 9 min 10 s | 759 MB (earlier run) | all 751 the same |
| Firefox 153 | 2.1 GB zip | zip download | 10 min 35 s | 2.1 GB | 750 the same, see below |
| WebKitGTK 2.52 (Safari's engine) | 2.1 GB zip | zip download | 11 min 11 s | 1.7 GB, packs in memory | 750 the same, see below |

Some runs shared the machine, so the times are rough. WebAssembly itself used 120 to 144 MB.
The Firefox and WebKitGTK runs came before a fix that also saves `sprites.stamp`, the 751st file.
The game doesn't need it; it only lets a later conversion keep its sprites.

## How it works

- `site/build.sh` (needs emsdk) builds it into `build/site/convert`: about 1.2 MB of static files.
- A content security policy lets the page load only its own files, so it has nowhere to send the game.
- The converter runs in a web worker. It reads the player's files in place; nothing is uploaded.
- The page's rules let it load only its own files. The app's version number comes from `version.html`, a sandboxed
  frame that asks GitHub for the latest release and can't see the page or the player's files.
- Chrome and Edge pick the game with `showDirectoryPicker`, because their window for a folder input says "upload".
  It refuses some system folders; dropping the folder on the page still works. Other browsers use the folder input.
- Big packs go to the browser's private disk space (OPFS), or to memory where there is none.
- Chrome and Edge write to a folder the player picks. Firefox and Safari have no
  `showDirectoryPicker`, so they get one uncompressed zip with `3ds/pif3ds/packs/` inside.
- In Chrome and Edge the player can pick the SD card itself, or its `3ds`, `pif3ds` or `packs` folder.
- No threads: they need COOP/COEP headers, which GitHub Pages can't send.

## Not tested

- Windows, macOS, real Safari, a real SD card, and picking the top of a drive.
- Choosing a folder (rather than a zip) in Firefox and Safari: their test drivers can't.

## Learned

- The folder input needs `autocomplete="off"`. Without it Chromium saves 28,673 paths in the
  tab's history and, under automation, kills the page.
- Test Chromium with `LC_ALL=C.UTF-8`, or files with accents read as empty and 14 songs go missing.
- WebKitGTK needs its FileSystem, AccessHandle and StorageAPI features turned on, and has no OPFS
  in an automated session.
- Chromium asks Google Safe Browsing about files as a page saves them.
