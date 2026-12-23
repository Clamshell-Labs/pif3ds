#pragma once
// The setup screen (C4 of docs/ON_DEVICE_CONVERTER.md): finds the player's
// Infinite Fusion files on the SD card, converts them into packs on the
// console with a progress bar, then restarts the app into the game.
#include <citro2d.h>

namespace pif::app {

enum class SetupResult {
  Play,     // packs are ready (or bundled in RomFS): start the game
  Quit,     // the player left, or there is nothing to play yet
  Again,    // look for the files once more
  Restart,  // packs were just made: restart for a clean heap
};

// Runs before any game memory is reserved, so the converter has the heap.
SetupResult run_setup(C3D_RenderTarget* top, C3D_RenderTarget* bottom);

}  // namespace pif::app
