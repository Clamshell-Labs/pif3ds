#pragma once
// Self-update (C5, docs/SELF_UPDATE.md): a background check against the
// latest GitHub release's update.json, then download, verify and install the
// new CIA over this one, and restart into it.
#include <citro2d.h>

#include "update/manifest.h"

namespace pif::app::updater {

// Only an installed release CIA updates itself: not a .3dsx, and not the
// development build with packs in RomFS (an update would drop its packs).
bool supported();

// Deletes what a previous update left in sdmc:/3ds/pif3ds/update.
void cleanup_staged();

enum class State { Idle, Checking, UpToDate, Available, Failed };
// Starts a check on a worker thread unless one is running or an update was
// already found (at start-up, and again from Options).
void start_check();
State state();
// Valid once state() is Available.
const update::Manifest& available();
// One line for Options: "Checking...", "Up to date (version 0.1.0)", ...
const char* status_text();
// Joins the worker; call before exit.
void shutdown();

// Full-screen download, verify and install with a progress bar. True when the
// new version is installed and the app should restart into it.
bool run_install(C3D_RenderTarget* top, C3D_RenderTarget* bottom);

}  // namespace pif::app::updater
