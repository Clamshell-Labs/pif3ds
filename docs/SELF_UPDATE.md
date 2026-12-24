# Self-update and releases plan

> Status (C5, D-066): built. `release.yml`, `src/update/` (update.json, SHA-256), `src/app/net.cpp`
> (curl + mbedTLS), `src/app/updater.cpp` (check, download, verify, install). Differences from the
> plan below: "newer" compares MAJOR.MINOR.MICRO (no separate build counter); the CIA title
> version stays 0.0.0 (makerom); Options → "Check for updates" is not built yet.
>
> To release: on GitHub, Actions → release → Run workflow, and give a version like `0.1.0` (or push
> a tag like `v0.1.0`). The workflow builds the files, then makes the tag and the release.
>
> Release notes: write `release-notes/0.1.0.md` on main before releasing. To change the notes of a
> release that is out, edit that file on main: `release-notes.yml` puts it on the release page and
> leaves the files alone. Text typed on the release page itself is replaced the next time the file changes.

Status: **plan only** (2026-12-21). Milestone C5 in `docs/ON_DEVICE_CONVERTER.md`. Modelled on
SV3DS and forge.store (see §3 of that doc).

## 1. What the player sees

- The title screen checks for a newer version in the background while the player is already
  pressing buttons. Nothing waits on the network.
- When one exists, a small notice on the bottom screen: "Version 1.4 is out. Update / Not now".
  Not now hides it until the next launch. Options → "Check for updates" checks on demand.
- Update: progress bar for the download, then "Installing…", then the app restarts into the new
  version. Saves, options and converted packs stay. If the new version needs packs reconverted,
  the setup screen does only those steps (stamp logic, converter doc §4.7).
- The app's version is shown in a corner of the launch screen.

## 2. Release pipeline (GitHub, public repo `clamshell-labs/pif3ds`)

A GitHub Actions workflow `release.yml`, triggered by pushing a tag `vMAJOR.MINOR.PATCH`:

1. Runs `make logo-src logo-banner home-menu-art` (SteamGridDB logo and icon, approved
   fetching them in the release build), then builds with the existing toolchain image (`scripts/docker-build-image.sh`, `scripts/dkp.sh`),
   the same as `ci.yml`. No packs, ever: the public CIA has only our code.
2. Sets the CIA title version from the tag (makerom `-major/-minor/-micro`), so the version
   the app reads from AM matches the release.
3. Runs `tools/ci/check_cia.py` (exheader: 124 MB, 804 MHz, L2, DSP mapping, and add: the
   services the updater needs, `http:C`, `ac:u`, `soc:U`, `am:net`).
4. Attaches to the release: `pif3ds.cia` (CIA only, D-063), `SHA256SUMS.txt`,
   `update.json`, and a QR code PNG for `releases/latest/download/pif3ds.cia`.

`update.json` (small, under 4 KB):

```json
{ "version": "1.4.0", "build": 14, "min_data_format": 3,
  "cia": { "name": "pif3ds.cia", "size": 712345, "sha256": "…" },
  "notes": "Route 3, faster setup." }
```

`build` only ever increases. `min_data_format` tells old apps whether the update will reconvert.

Who pushes tags: the sandbox may not be able to create releases or tags (earlier sessions
couldn't), so the workflow only needs a tag push, which can be done from GitHub's web UI
("Draft a new release" → new tag). If tag pushes from Claude work, Claude does it after a merge.

## 3. The check

- One HTTPS GET of `https://github.com/clamshell-labs/pif3ds/releases/latest/download/update.json`.
  It's a redirect to GitHub's CDN, needs no API token and isn't subject to the API's
  60-requests-per-hour limit. (forge.store uses the API first and this file as fallback; we
  can use only the file.)
- Timeouts as forge.store learned the hard way: 20 s to connect, 30 s total, 3 tries 10 s
  apart, on a worker thread. Offline or failure: say nothing at the title, report it only in
  Options → Check for updates.
- Newer means `build` greater than the running app's build number.

## 4. Download and install

1. Download the CIA to `sdmc:/3ds/pif3ds/update/pif3ds.cia.part`, then flush and rename.
2. Check size and SHA-256 against `update.json`. Mismatch → delete, show the error, keep running.
3. Check the CIA's title ID equals ours and its version equals the release.
4. Install with AM: `AM_StartCiaInstall(MEDIATYPE_SD)`, write in chunks with a progress bar,
   `AM_FinishCiaInstall`. This overwrites the installed title in place; never delete the old
   title first. On any failure, `AM_CancelCIAInstall` and keep running the old version.
5. Restart: `APT_PrepareToDoApplicationJump` / `APT_DoApplicationJump` into our own title ID
   (or `aptSetChainloaderToSelf` and exit), delete the staged file on next launch.

No `.3dsx` update path: releases are CIA only (D-063).

## 5. Networking stack

libctru's `httpc` uses the system's old TLS stack, which has been unreliable with GitHub's
servers in other homebrew. Use devkitPro's `3ds-curl` + `3ds-mbedtls` portlibs (what
forge.store and Universal-Updater use) with a CA bundle in RomFS, follow redirects, and
`soc:U` initialised only while checking or downloading. Expect ~400–600 KB more CIA size.
Spike this early in C5 on hardware, since Azahar's network emulation proves little.

## 6. Risks

| Risk | Mitigation |
|---|---|
| TLS to GitHub fails on the console | curl + mbedTLS + bundled CA; test on hardware first in C5 |
| Interrupted install bricks the title | AM writes a separate transaction and keeps the old title until finish; staged file is verified before install starts |
| A bad release reaches players | Releases come only from tags after green CI; the CIA is tested on hardware before tagging |
| Old installs (before C5) can't update themselves | One manual install of the first C5 CIA, as forge.store notes |
| GitHub rate limits or outage | No API use; failure is silent at the title |
